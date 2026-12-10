#include "Syscall.h"
#include "ArchTypes.h"
#include "CpuControl.h"
#include "Cpuid.h"
#include "FreestandingRuntime.h"
#include "Gdt.h"
#include "KernelHeap.h"
#include "Keyboard.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "PortIO.h"
#include "Serial.h"
#include "Timer.h"
#include "UserProcess.h"
#include "Vfs.h"

#include <stddef.h>

#define PTE_PRESENT_BIT         (1ULL << 0)
#define PTE_WRITABLE_BIT        (1ULL << 1)
#define PTE_USER_BIT            (1ULL << 2)
#define SYSCALL_MAX_WRITE_CHUNK 4096ULL
#define SYSCALL_MAX_READ_CHUNK  256ULL
#define SYSCALL_MAX_FS_READ     4096ULL
#define SYSCALL_MAX_DIR_ENTRIES 32ULL

typedef struct __attribute__((packed)) NullIdtr {
    uint16_t limit;
    uint64_t base;
} NullIdtr;

extern void syscall_entry(void);

static uint64_t g_next_exec_pid = 201ULL;

void syscall_initialize(void) {
    CpuFeatures features;
    cpuid_detect_features(&features);
    if (!features.has_syscall) {
        KERNEL_PANIC("CPU Does Not Support SYSCALL/SYSRET Instructions");
    }

    uint64_t efer = cpu_read_msr(IA32_EFER_MSR);
    cpu_write_msr(IA32_EFER_MSR, efer | IA32_EFER_SCE_BIT);

    /*
     * IA32_STAR[47:32] = Kernel CS (0x08 -> SS=0x10 On SYSCALL)
     * IA32_STAR[63:48] = Base Selector Before User Data/Code (0x10 -> SS=0x1B, CS=0x23 On SYSRET)
     */
    uint64_t star = ((uint64_t)GDT_KERNEL_DATA_SELECTOR << 48U) |
                    ((uint64_t)GDT_KERNEL_CODE_SELECTOR << 32U);
    cpu_write_msr(IA32_STAR_MSR, star);
    cpu_write_msr(IA32_LSTAR_MSR, (uint64_t)(uintptr_t)syscall_entry);

    /* Mask IF (Bit 9), DF (Bit 10), TF (Bit 8), And AC (Bit 18) Upon Entering Kernel. */
    uint64_t fmask = (1ULL << 8) | (1ULL << 9) | (1ULL << 10) | (1ULL << 18);
    cpu_write_msr(IA32_FMASK_MSR, fmask);

    serial_write_line("[DOS SYSCALL] SYSCALL/SYSRET Configured (ABI Version 1)");
}

bool syscall_validate_user_buffer(const AddressSpace *space,
                                  uint64_t user_ptr,
                                  uint64_t byte_length,
                                  bool require_writable) {
    if (space == NULL || byte_length == 0ULL || user_ptr < USER_SPACE_MIN_ADDR) {
        return false;
    }
    if (user_ptr >= USER_SPACE_MAX_ADDR || byte_length > (USER_SPACE_MAX_ADDR - user_ptr)) {
        return false;
    }

    uint64_t first_page = user_ptr & ~(PAGE_SIZE - 1ULL);
    uint64_t last_page = (user_ptr + byte_length - 1ULL) & ~(PAGE_SIZE - 1ULL);

    for (uint64_t page = first_page; page <= last_page; page += PAGE_SIZE) {
        uint64_t raw_pte = 0ULL;
        if (!vmm_translate(space, page, NULL, &raw_pte)) {
            return false;
        }
        if ((raw_pte & PTE_PRESENT_BIT) == 0ULL || (raw_pte & PTE_USER_BIT) == 0ULL) {
            return false;
        }
        if (require_writable && (raw_pte & PTE_WRITABLE_BIT) == 0ULL) {
            return false;
        }
        if (page == last_page) {
            break;
        }
    }

    return true;
}

static int64_t copy_user_cstr(const AddressSpace *space,
                              uint64_t user_ptr,
                              char *kernel_buf,
                              size_t kernel_cap) {
    if (space == NULL || kernel_buf == NULL || kernel_cap == 0U ||
        user_ptr < USER_SPACE_MIN_ADDR || user_ptr >= USER_SPACE_MAX_ADDR) {
        return SYSCALL_ERR_FAULT;
    }

    for (size_t i = 0U; i < kernel_cap; i++) {
        uint64_t addr = user_ptr + (uint64_t)i;
        if (!syscall_validate_user_buffer(space, addr, 1ULL, false)) {
            kernel_buf[0] = '\0';
            return SYSCALL_ERR_FAULT;
        }
        char ch = *(const char *)(uintptr_t)addr;
        kernel_buf[i] = ch;
        if (ch == '\0') {
            return SYSCALL_OK;
        }
    }

    kernel_buf[kernel_cap - 1U] = '\0';
    return SYSCALL_ERR_INVALID_ARG;
}

static int64_t handle_sys_write(const ActiveUserProcess *proc,
                                uint64_t fd,
                                uint64_t user_buf,
                                uint64_t length) {
    if (fd != 1ULL && fd != 2ULL) {
        return SYSCALL_ERR_INVALID_ARG;
    }
    if (length == 0ULL) {
        return 0LL;
    }
    if (length > SYSCALL_MAX_WRITE_CHUNK) {
        length = SYSCALL_MAX_WRITE_CHUNK;
    }
    if (!syscall_validate_user_buffer(&proc->address_space, user_buf, length, false)) {
        return SYSCALL_ERR_FAULT;
    }

    const char *src = (const char *)(uintptr_t)user_buf;
    for (uint64_t i = 0ULL; i < length; i++) {
        serial_write_char(src[i]);
    }

    return (int64_t)length;
}

static int64_t handle_sys_read(const ActiveUserProcess *proc,
                               uint64_t fd,
                               uint64_t user_buf,
                               uint64_t length) {
    if (fd != 0ULL) {
        return SYSCALL_ERR_INVALID_ARG;
    }
    if (length == 0ULL) {
        return 0LL;
    }
    if (length > SYSCALL_MAX_READ_CHUNK) {
        length = SYSCALL_MAX_READ_CHUNK;
    }
    if (!syscall_validate_user_buffer(&proc->address_space, user_buf, length, true)) {
        return SYSCALL_ERR_FAULT;
    }

    char *dst = (char *)(uintptr_t)user_buf;
    size_t count = 0U;

    while (count == 0U) {
        char ch = 0;
        if (keyboard_read_char(&ch) || serial_try_read_char(&ch)) {
            if (ch == '\r') {
                ch = '\n';
            }
            dst[count++] = ch;
            break;
        }
        cpu_enable_interrupts();
        cpu_halt_once();
        cpu_disable_interrupts();
    }

    while (count < (size_t)length) {
        char ch = 0;
        if (!keyboard_read_char(&ch) && !serial_try_read_char(&ch)) {
            break;
        }
        if (ch == '\r') {
            ch = '\n';
        }
        dst[count++] = ch;
    }

    return (int64_t)count;
}

static int64_t handle_sys_meminfo(const ActiveUserProcess *proc, uint64_t user_info_ptr) {
    if (!syscall_validate_user_buffer(&proc->address_space,
                                      user_info_ptr,
                                      sizeof(DosMemInfo),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }

    PhysicalMemoryStatistics pmm_stats;
    pmm_get_statistics(&pmm_stats);

    HeapStatistics heap_stats;
    heap_get_statistics(&heap_stats);

    DosMemInfo info;
    memzero(&info, sizeof(info));
    info.total_frames = pmm_stats.total_frames;
    info.free_frames = pmm_stats.free_frames;
    info.allocated_frames = pmm_stats.allocated_frames;
    info.reserved_frames = pmm_stats.reserved_frames;
    info.page_size_bytes = PAGE_SIZE;
    info.heap_total_bytes = heap_stats.total_mapped_bytes;
    info.heap_used_bytes = heap_stats.used_payload_bytes;
    info.heap_free_bytes = heap_stats.free_payload_bytes;
    info.uptime_ticks = timer_get_ticks();
    info.uptime_ms = timer_get_uptime_ms();

    *(DosMemInfo *)(uintptr_t)user_info_ptr = info;
    return SYSCALL_OK;
}

__attribute__((noreturn))
static void handle_sys_reboot(void) {
    cpu_disable_interrupts();
    serial_write_line("[DOS POWER] Reboot Requested Via System Call; Resetting Platform...");

    /* Attempt Q35 ICH9 PCI Reset Control Register (0xCF9). */
    port_out_u8(0x0CF9U, 0x02U);
    port_io_wait();
    port_out_u8(0x0CF9U, 0x06U);
    port_io_wait();

    /* Attempt 8042 PS/2 Controller CPU Reset Pulse. */
    for (uint32_t spin = 0U; spin < 100000U; spin++) {
        if ((port_in_u8(0x64U) & 0x02U) == 0U) {
            break;
        }
    }
    port_out_u8(0x64U, 0xFEU);

    /* Fallback: Triple-Fault Via Null IDT To Force Platform Reset. */
    NullIdtr null_idtr = {0U, 0ULL};
    __asm__ volatile("lidt %0\n\tint3" : : "m"(null_idtr));
    cpu_halt_forever();
}

static int64_t handle_sys_exec(const ActiveUserProcess *proc,
                               uint64_t user_path_ptr,
                               uint64_t user_status_ptr) {
    char kernel_path[VFS_MAX_PATH_LEN];
    int64_t path_status = copy_user_cstr(&proc->address_space,
                                         user_path_ptr,
                                         kernel_path,
                                         sizeof(kernel_path));
    if (path_status != SYSCALL_OK) {
        return path_status;
    }

    if (user_status_ptr != 0ULL &&
        !syscall_validate_user_buffer(&proc->address_space,
                                      user_status_ptr,
                                      sizeof(DosProcessStatus),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }

    uint64_t child_pid = g_next_exec_pid++;
    UserProcessResult run_res = user_process_run_from_vfs(kernel_path, child_pid);

    if (user_status_ptr != 0ULL) {
        DosProcessStatus out_status;
        memzero(&out_status, sizeof(out_status));
        out_status.process_id = child_pid;
        out_status.exit_code = run_res.exit_code;
        out_status.fault_vector = run_res.fault_vector;
        out_status.launched = run_res.launched ? 1U : 0U;
        out_status.terminated_by_fault = run_res.terminated_by_fault ? 1U : 0U;
        *(DosProcessStatus *)(uintptr_t)user_status_ptr = out_status;
    }

    return run_res.launched ? SYSCALL_OK : SYSCALL_ERR_NOT_FOUND;
}

static int64_t handle_sys_fs_list(const ActiveUserProcess *proc,
                                  uint64_t user_path_ptr,
                                  uint64_t user_entries_ptr,
                                  uint64_t max_entries) {
    if (max_entries == 0ULL) {
        return SYSCALL_ERR_INVALID_ARG;
    }
    if (max_entries > SYSCALL_MAX_DIR_ENTRIES) {
        max_entries = SYSCALL_MAX_DIR_ENTRIES;
    }

    char kernel_path[VFS_MAX_PATH_LEN];
    int64_t path_status = copy_user_cstr(&proc->address_space,
                                         user_path_ptr,
                                         kernel_path,
                                         sizeof(kernel_path));
    if (path_status != SYSCALL_OK) {
        return path_status;
    }

    uint64_t out_bytes = max_entries * (uint64_t)sizeof(DosDirEntry);
    if (!syscall_validate_user_buffer(&proc->address_space, user_entries_ptr, out_bytes, true)) {
        return SYSCALL_ERR_FAULT;
    }

    VfsDirEntryInfo *kentries = (VfsDirEntryInfo *)kmalloc((size_t)max_entries * sizeof(VfsDirEntryInfo));
    if (kentries == NULL) {
        return SYSCALL_ERR_IO;
    }

    size_t entry_count = 0U;
    VfsStatus status = vfs_list_directory(kernel_path, kentries, (size_t)max_entries, &entry_count);
    if (status != VFS_OK) {
        kfree(kentries);
        return (status == VFS_ERR_NOT_FOUND) ? SYSCALL_ERR_NOT_FOUND : SYSCALL_ERR_INVALID_ARG;
    }

    DosDirEntry *u_entries = (DosDirEntry *)(uintptr_t)user_entries_ptr;
    for (size_t i = 0U; i < entry_count; i++) {
        memzero(&u_entries[i], sizeof(u_entries[i]));
        u_entries[i].inode_id = kentries[i].inode_id;
        u_entries[i].node_type = (kentries[i].type == VFS_NODE_DIRECTORY)
            ? DOS_USER_NODE_DIR
            : DOS_USER_NODE_FILE;
        (void)cstr_copy_bounded(u_entries[i].name, kentries[i].name, sizeof(u_entries[i].name));
    }

    kfree(kentries);
    return (int64_t)entry_count;
}

static int64_t handle_sys_fs_read(const ActiveUserProcess *proc,
                                  uint64_t user_path_ptr,
                                  uint64_t user_buf,
                                  uint64_t max_bytes) {
    if (max_bytes == 0ULL) {
        return 0LL;
    }
    if (max_bytes > SYSCALL_MAX_FS_READ) {
        max_bytes = SYSCALL_MAX_FS_READ;
    }

    char kernel_path[VFS_MAX_PATH_LEN];
    int64_t path_status = copy_user_cstr(&proc->address_space,
                                         user_path_ptr,
                                         kernel_path,
                                         sizeof(kernel_path));
    if (path_status != SYSCALL_OK) {
        return path_status;
    }

    if (!syscall_validate_user_buffer(&proc->address_space, user_buf, max_bytes, true)) {
        return SYSCALL_ERR_FAULT;
    }

    VfsFileHandle *handle = NULL;
    VfsStatus open_status = vfs_open(kernel_path, VFS_OPEN_READ, &handle);
    if (open_status != VFS_OK) {
        return (open_status == VFS_ERR_NOT_FOUND) ? SYSCALL_ERR_NOT_FOUND : SYSCALL_ERR_INVALID_ARG;
    }

    void *kbuf = kmalloc((size_t)max_bytes);
    if (kbuf == NULL) {
        (void)vfs_close(handle);
        return SYSCALL_ERR_IO;
    }

    size_t bytes_read = 0U;
    VfsStatus read_status = vfs_read(handle, kbuf, (size_t)max_bytes, &bytes_read);
    (void)vfs_close(handle);
    if (read_status != VFS_OK) {
        kfree(kbuf);
        return SYSCALL_ERR_IO;
    }

    if (bytes_read > 0U) {
        memcpy((void *)(uintptr_t)user_buf, kbuf, bytes_read);
    }

    kfree(kbuf);
    return (int64_t)bytes_read;
}

void syscall_dispatch(SyscallFrame *frame) {
    const ActiveUserProcess *proc = user_process_get_active();
    if (frame == NULL || proc == NULL) {
        KERNEL_PANIC("Syscall Entered Without Active User Process");
    }

    if (!vmm_is_canonical_address(frame->user_rip) || frame->user_rip >= USER_SPACE_MAX_ADDR) {
        user_process_abort_from_fault(13ULL);
    }

    /* Preserve Standard User Arithmetic Flags And Enforce IF=1 On SYSRET. */
    frame->user_rflags = (frame->user_rflags & 0x0000000000000CD7ULL) | 0x202ULL;

    switch (frame->rax) {
        case SYS_ABI_VERSION:
            frame->rax = (uint64_t)DOS_SYSCALL_ABI_VERSION;
            break;
        case SYS_GETPID:
            frame->rax = proc->process_id;
            break;
        case SYS_WRITE:
            frame->rax = (uint64_t)handle_sys_write(proc, frame->rdi, frame->rsi, frame->rdx);
            break;
        case SYS_EXIT:
            user_process_exit_to_kernel((int64_t)frame->rdi);
            break;
        case SYS_READ:
            frame->rax = (uint64_t)handle_sys_read(proc, frame->rdi, frame->rsi, frame->rdx);
            break;
        case SYS_MEMINFO:
            frame->rax = (uint64_t)handle_sys_meminfo(proc, frame->rdi);
            break;
        case SYS_REBOOT:
            handle_sys_reboot();
            break;
        case SYS_EXEC:
            frame->rax = (uint64_t)handle_sys_exec(proc, frame->rdi, frame->rsi);
            break;
        case SYS_FS_LIST:
            frame->rax = (uint64_t)handle_sys_fs_list(proc, frame->rdi, frame->rsi, frame->rdx);
            break;
        case SYS_FS_READ:
            frame->rax = (uint64_t)handle_sys_fs_read(proc, frame->rdi, frame->rsi, frame->rdx);
            break;
        default:
            frame->rax = (uint64_t)SYSCALL_ERR_NOSYS;
            break;
    }
}
