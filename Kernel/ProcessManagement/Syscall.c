#include "Syscall.h"
#include "ArchTypes.h"
#include "CpuControl.h"
#include "Cpuid.h"
#include "Dns.h"
#include "Framebuffer.h"
#include "FreestandingRuntime.h"
#include "Gdt.h"
#include "InputEvent.h"
#include "Ipv4.h"
#include "KernelHeap.h"
#include "Keyboard.h"
#include "NetDevice.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "PortIO.h"
#include "RtcClock.h"
#include "Serial.h"
#include "AcpiPower.h"
#include "Socket.h"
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
#define SYSCALL_MAX_NET_IO      1024ULL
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

    uint64_t star = ((uint64_t)GDT_KERNEL_DATA_SELECTOR << 48U) |
                    ((uint64_t)GDT_KERNEL_CODE_SELECTOR << 32U);
    cpu_write_msr(IA32_STAR_MSR, star);
    cpu_write_msr(IA32_LSTAR_MSR, (uint64_t)(uintptr_t)syscall_entry);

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
    user_process_capture_output(src, (size_t)length);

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

    port_out_u8(0x0CF9U, 0x02U);
    port_io_wait();
    port_out_u8(0x0CF9U, 0x06U);
    port_io_wait();

    for (uint32_t spin = 0U; spin < 100000U; spin++) {
        if ((port_in_u8(0x64U) & 0x02U) == 0U) {
            break;
        }
    }
    port_out_u8(0x64U, 0xFEU);

    NullIdtr null_idtr = {0U, 0ULL};
    __asm__ volatile("lidt %0\n\tint3" : : "m"(null_idtr));
    cpu_halt_forever();
}

__attribute__((noreturn))
static void handle_sys_poweroff(void) {
    acpi_power_shutdown();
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
        out_status.output_length = run_res.output_length;
        if (run_res.output_length > 0U) {
            memcpy(out_status.output, run_res.output, (size_t)run_res.output_length + 1U);
        }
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
    if (entry_count > (size_t)max_entries) {
        entry_count = (size_t)max_entries;
    }

    DosDirEntry *u_entries = (DosDirEntry *)(uintptr_t)user_entries_ptr;
    size_t base_len = cstr_bounded_length(kernel_path, sizeof(kernel_path));
    for (size_t i = 0U; i < entry_count; i++) {
        memzero(&u_entries[i], sizeof(u_entries[i]));
        u_entries[i].inode_id = kentries[i].inode_id;
        u_entries[i].node_type = (kentries[i].type == VFS_NODE_DIRECTORY)
            ? DOS_USER_NODE_DIR
            : DOS_USER_NODE_FILE;
        (void)cstr_copy_bounded(u_entries[i].name, kentries[i].name, sizeof(u_entries[i].name));

        char child_path[VFS_MAX_PATH_LEN];
        (void)cstr_copy_bounded(child_path, kernel_path, sizeof(child_path));
        if (base_len > 1U && (base_len + 1U) < sizeof(child_path)) {
            child_path[base_len] = '/';
            child_path[base_len + 1U] = '\0';
        }
        size_t cur_len = cstr_bounded_length(child_path, sizeof(child_path));
        size_t name_idx = 0U;
        while (kentries[i].name[name_idx] != '\0' && (cur_len + 1U) < sizeof(child_path)) {
            child_path[cur_len++] = kentries[i].name[name_idx++];
        }
        child_path[cur_len] = '\0';

        VfsNodeInfo child_info;
        if (vfs_stat(child_path, &child_info) == VFS_OK) {
            u_entries[i].size_bytes = (uint32_t)child_info.size_bytes;
        }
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

static int64_t handle_sys_fs_write(const ActiveUserProcess *proc,
                                   uint64_t user_path_ptr,
                                   uint64_t user_buf,
                                   uint64_t length) {
    if (length > SYSCALL_MAX_FS_READ) {
        return SYSCALL_ERR_INVALID_ARG;
    }

    char kernel_path[VFS_MAX_PATH_LEN];
    int64_t path_status = copy_user_cstr(&proc->address_space,
                                         user_path_ptr,
                                         kernel_path,
                                         sizeof(kernel_path));
    if (path_status != SYSCALL_OK) {
        return path_status;
    }

    void *kbuf = NULL;
    if (length > 0ULL) {
        if (!syscall_validate_user_buffer(&proc->address_space, user_buf, length, false)) {
            return SYSCALL_ERR_FAULT;
        }
        kbuf = kmalloc((size_t)length);
        if (kbuf == NULL) {
            return SYSCALL_ERR_IO;
        }
        memcpy(kbuf, (const void *)(uintptr_t)user_buf, (size_t)length);
    }

    VfsFileHandle *handle = NULL;
    VfsStatus open_status = vfs_open(kernel_path,
                                     VFS_OPEN_WRITE | VFS_OPEN_CREATE | VFS_OPEN_TRUNCATE,
                                     &handle);
    if (open_status != VFS_OK) {
        if (kbuf != NULL) {
            kfree(kbuf);
        }
        if (open_status == VFS_ERR_NOT_FOUND) {
            return SYSCALL_ERR_NOT_FOUND;
        }
        return (open_status == VFS_ERR_READ_ONLY || open_status == VFS_ERR_IO || open_status == VFS_ERR_NO_SPACE)
            ? SYSCALL_ERR_IO
            : SYSCALL_ERR_INVALID_ARG;
    }

    size_t written = 0U;
    VfsStatus write_status = VFS_OK;
    if (length > 0ULL) {
        write_status = vfs_write(handle, kbuf, (size_t)length, &written);
        kfree(kbuf);
    }
    (void)vfs_close(handle);
    if (write_status != VFS_OK) {
        return SYSCALL_ERR_IO;
    }
    return (int64_t)written;
}

static int64_t handle_sys_fs_mkdir(const ActiveUserProcess *proc, uint64_t user_path_ptr) {
    char kernel_path[VFS_MAX_PATH_LEN];
    int64_t path_status = copy_user_cstr(&proc->address_space,
                                         user_path_ptr,
                                         kernel_path,
                                         sizeof(kernel_path));
    if (path_status != SYSCALL_OK) {
        return path_status;
    }

    VfsStatus st = vfs_create_directory(kernel_path);
    if (st == VFS_OK) {
        return SYSCALL_OK;
    }
    if (st == VFS_ERR_ALREADY_EXISTS) {
        return SYSCALL_ERR_EXISTS;
    }
    if (st == VFS_ERR_NOT_FOUND) {
        return SYSCALL_ERR_NOT_FOUND;
    }
    return (st == VFS_ERR_INVALID_PATH || st == VFS_ERR_INVALID_ARG) ? SYSCALL_ERR_INVALID_ARG : SYSCALL_ERR_IO;
}

static int64_t handle_sys_fs_remove(const ActiveUserProcess *proc, uint64_t user_path_ptr) {
    char kernel_path[VFS_MAX_PATH_LEN];
    int64_t path_status = copy_user_cstr(&proc->address_space,
                                         user_path_ptr,
                                         kernel_path,
                                         sizeof(kernel_path));
    if (path_status != SYSCALL_OK) {
        return path_status;
    }

    /* Protect Core Root & System Binaries From Accidental User-Space Deletion. */
    if (cstr_compare(kernel_path, "/") == 0 ||
        cstr_compare(kernel_path, "/System") == 0 ||
        cstr_compare(kernel_path, "/System/Desktop.elf") == 0 ||
        cstr_compare(kernel_path, "/System/Shell.elf") == 0) {
        return SYSCALL_ERR_INVALID_ARG;
    }

    VfsStatus st = vfs_remove(kernel_path);
    if (st == VFS_OK) {
        return SYSCALL_OK;
    }
    if (st == VFS_ERR_NOT_FOUND) {
        return SYSCALL_ERR_NOT_FOUND;
    }
    return (st == VFS_ERR_NOT_EMPTY || st == VFS_ERR_INVALID_PATH || st == VFS_ERR_INVALID_ARG)
        ? SYSCALL_ERR_INVALID_ARG
        : SYSCALL_ERR_IO;
}

static int64_t handle_sys_net_info(const ActiveUserProcess *proc, uint64_t user_info_ptr) {
    if (!syscall_validate_user_buffer(&proc->address_space,
                                      user_info_ptr,
                                      sizeof(DosNetInfo),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }

    NetConfig cfg;
    ipv4_get_config(&cfg);
    NetDevice *nic = net_device_get_primary();

    DosNetInfo info;
    memzero(&info, sizeof(info));
    info.local_ip = cfg.local_ip;
    info.subnet_mask = cfg.subnet_mask;
    info.gateway_ip = cfg.gateway_ip;
    info.dns_ip = cfg.dns_ip;
    info.dns_port = cfg.dns_port;
    if (nic != NULL) {
        info.link_up = nic->link_up ? 1U : 0U;
        memcpy(info.mac, nic->mac_addr, sizeof(info.mac));
        info.tx_packets = nic->tx_packets;
        info.rx_packets = nic->rx_packets;
    }

    *(DosNetInfo *)(uintptr_t)user_info_ptr = info;
    return SYSCALL_OK;
}

static int64_t handle_sys_net_connect(const ActiveUserProcess *proc,
                                      int64_t fd,
                                      uint64_t user_ep_ptr) {
    if (!syscall_validate_user_buffer(&proc->address_space,
                                      user_ep_ptr,
                                      sizeof(DosNetEndpoint),
                                      false)) {
        return SYSCALL_ERR_FAULT;
    }
    const DosNetEndpoint *ep = (const DosNetEndpoint *)(const void *)(uintptr_t)user_ep_ptr;
    return socket_connect(fd, proc->process_id, ep->ipv4, ep->port);
}

static int64_t handle_sys_net_send(const ActiveUserProcess *proc,
                                   int64_t fd,
                                   uint64_t user_buf,
                                   uint64_t length,
                                   uint64_t user_ep_ptr) {
    if (length == 0ULL) {
        return 0LL;
    }
    if (length > SYSCALL_MAX_NET_IO) {
        length = SYSCALL_MAX_NET_IO;
    }
    if (!syscall_validate_user_buffer(&proc->address_space, user_buf, length, false)) {
        return SYSCALL_ERR_FAULT;
    }

    uint32_t dst_ip = 0U;
    uint16_t dst_port = 0U;
    if (user_ep_ptr != 0ULL) {
        if (!syscall_validate_user_buffer(&proc->address_space,
                                          user_ep_ptr,
                                          sizeof(DosNetEndpoint),
                                          false)) {
            return SYSCALL_ERR_FAULT;
        }
        const DosNetEndpoint *ep = (const DosNetEndpoint *)(const void *)(uintptr_t)user_ep_ptr;
        dst_ip = ep->ipv4;
        dst_port = ep->port;
    }

    uint8_t kbuf[SYSCALL_MAX_NET_IO];
    memcpy(kbuf, (const void *)(uintptr_t)user_buf, (size_t)length);
    return socket_send(fd, proc->process_id, kbuf, (size_t)length, dst_ip, dst_port);
}

static int64_t handle_sys_net_recv(const ActiveUserProcess *proc,
                                   int64_t fd,
                                   uint64_t user_buf,
                                   uint64_t max_len,
                                   uint64_t user_ep_ptr) {
    if (max_len == 0ULL) {
        return 0LL;
    }
    if (max_len > SYSCALL_MAX_NET_IO) {
        max_len = SYSCALL_MAX_NET_IO;
    }
    if (!syscall_validate_user_buffer(&proc->address_space, user_buf, max_len, true)) {
        return SYSCALL_ERR_FAULT;
    }
    if (user_ep_ptr != 0ULL &&
        !syscall_validate_user_buffer(&proc->address_space,
                                      user_ep_ptr,
                                      sizeof(DosNetEndpoint),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }

    uint8_t kbuf[SYSCALL_MAX_NET_IO];
    uint32_t src_ip = 0U;
    uint16_t src_port = 0U;
    int64_t got = socket_recv(fd,
                              proc->process_id,
                              kbuf,
                              (size_t)max_len,
                              &src_ip,
                              &src_port,
                              3000ULL);
    if (got > 0LL) {
        memcpy((void *)(uintptr_t)user_buf, kbuf, (size_t)got);
        if (user_ep_ptr != 0ULL) {
            DosNetEndpoint *ep = (DosNetEndpoint *)(void *)(uintptr_t)user_ep_ptr;
            ep->ipv4 = src_ip;
            ep->port = src_port;
            ep->reserved = 0U;
        }
    }
    return got;
}

static int64_t handle_sys_net_resolve(const ActiveUserProcess *proc,
                                      uint64_t user_host_ptr,
                                      uint64_t user_ip_ptr) {
    char host[128];
    int64_t host_status = copy_user_cstr(&proc->address_space, user_host_ptr, host, sizeof(host));
    if (host_status != SYSCALL_OK) {
        return host_status;
    }
    if (!syscall_validate_user_buffer(&proc->address_space, user_ip_ptr, sizeof(uint32_t), true)) {
        return SYSCALL_ERR_FAULT;
    }

    uint32_t resolved = 0U;
    if (!dns_resolve_ipv4(host, &resolved, 2500ULL)) {
        return SYSCALL_ERR_NOT_FOUND;
    }
    *(uint32_t *)(uintptr_t)user_ip_ptr = resolved;
    return SYSCALL_OK;
}

static int64_t handle_sys_net_ping(const ActiveUserProcess *proc,
                                   uint64_t target_ipv4,
                                   uint64_t user_rtt_ptr) {
    if (user_rtt_ptr != 0ULL &&
        !syscall_validate_user_buffer(&proc->address_space, user_rtt_ptr, sizeof(uint32_t), true)) {
        return SYSCALL_ERR_FAULT;
    }

    uint32_t rtt = 0U;
    if (!ipv4_ping((uint32_t)target_ipv4, 2500ULL, &rtt)) {
        return SYSCALL_ERR_IO;
    }
    if (user_rtt_ptr != 0ULL) {
        *(uint32_t *)(uintptr_t)user_rtt_ptr = rtt;
    }
    return SYSCALL_OK;
}

static int64_t handle_sys_rtc_time(const ActiveUserProcess *proc, uint64_t user_time_ptr) {
    if (!syscall_validate_user_buffer(&proc->address_space,
                                      user_time_ptr,
                                      sizeof(DosRtcTime),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }
    RtcDateTime rtc;
    if (rtc_read_datetime(&rtc) != DRIVER_STATUS_OK) {
        return SYSCALL_ERR_IO;
    }
    DosRtcTime out_t;
    out_t.year = rtc.year;
    out_t.month = rtc.month;
    out_t.day = rtc.day;
    out_t.hour = rtc.hour;
    out_t.minute = rtc.minute;
    out_t.second = rtc.second;
    out_t.reserved = 0U;
    *(DosRtcTime *)(uintptr_t)user_time_ptr = out_t;
    return SYSCALL_OK;
}

static void fill_user_fb_info(const FramebufferInfo *fb, uint64_t mapped_vaddr, DosFramebufferInfo *out_info) {
    memzero(out_info, sizeof(*out_info));
    out_info->mapped_address = mapped_vaddr;
    out_info->width = fb->width;
    out_info->height = fb->height;
    out_info->pitch = fb->pitch;
    out_info->size_bytes = fb->size_bytes;
    out_info->bpp = fb->bpp;
    out_info->red_shift = fb->red_shift;
    out_info->green_shift = fb->green_shift;
    out_info->blue_shift = fb->blue_shift;
    out_info->available = fb->available ? 1U : 0U;
}

static int64_t handle_sys_gfx_info(const ActiveUserProcess *proc, uint64_t user_info_ptr) {
    if (!syscall_validate_user_buffer(&proc->address_space,
                                      user_info_ptr,
                                      sizeof(DosFramebufferInfo),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }

    FramebufferInfo fb;
    framebuffer_get_info(&fb);
    if (!fb.available) {
        return SYSCALL_ERR_NOT_FOUND;
    }

    DosFramebufferInfo out_info;
    fill_user_fb_info(&fb, 0ULL, &out_info);
    *(DosFramebufferInfo *)(uintptr_t)user_info_ptr = out_info;
    return SYSCALL_OK;
}

static int64_t handle_sys_gfx_map(const ActiveUserProcess *proc, uint64_t user_info_ptr) {
    if (!syscall_validate_user_buffer(&proc->address_space,
                                      user_info_ptr,
                                      sizeof(DosFramebufferInfo),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }

    FramebufferInfo fb;
    framebuffer_get_info(&fb);
    if (!fb.available) {
        return SYSCALL_ERR_NOT_FOUND;
    }

    AddressSpace target_space = proc->address_space;
    if (!framebuffer_map_for_user(&target_space, USER_FRAMEBUFFER_VIRTUAL_BASE)) {
        return SYSCALL_ERR_IO;
    }

    DosFramebufferInfo out_info;
    fill_user_fb_info(&fb, USER_FRAMEBUFFER_VIRTUAL_BASE, &out_info);
    *(DosFramebufferInfo *)(uintptr_t)user_info_ptr = out_info;
    return SYSCALL_OK;
}

static int64_t handle_sys_input_poll(const ActiveUserProcess *proc,
                                     uint64_t user_ev_ptr,
                                     uint64_t timeout_ms) {
    if (!syscall_validate_user_buffer(&proc->address_space,
                                      user_ev_ptr,
                                      sizeof(DosInputEvent),
                                      true)) {
        return SYSCALL_ERR_FAULT;
    }
    if (timeout_ms > 5000ULL) {
        timeout_ms = 5000ULL;
    }

    DosInputEvent ev;
    memzero(&ev, sizeof(ev));
    bool got = input_event_poll(&ev, timeout_ms);
    *(DosInputEvent *)(uintptr_t)user_ev_ptr = ev;
    return got ? 1LL : 0LL;
}

void syscall_dispatch(SyscallFrame *frame) {
    const ActiveUserProcess *proc = user_process_get_active();
    if (frame == NULL || proc == NULL) {
        KERNEL_PANIC("Syscall Entered Without Active User Process");
    }

    if (!vmm_is_canonical_address(frame->user_rip) || frame->user_rip >= USER_SPACE_MAX_ADDR) {
        user_process_abort_from_fault(13ULL);
    }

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
        case SYS_NET_INFO:
            frame->rax = (uint64_t)handle_sys_net_info(proc, frame->rdi);
            break;
        case SYS_NET_SOCKET:
            frame->rax = (uint64_t)socket_open((uint32_t)frame->rdi, proc->process_id);
            break;
        case SYS_NET_CONNECT:
            frame->rax = (uint64_t)handle_sys_net_connect(proc, (int64_t)frame->rdi, frame->rsi);
            break;
        case SYS_NET_SEND:
            frame->rax = (uint64_t)handle_sys_net_send(proc, (int64_t)frame->rdi, frame->rsi, frame->rdx, frame->r10);
            break;
        case SYS_NET_RECV:
            frame->rax = (uint64_t)handle_sys_net_recv(proc, (int64_t)frame->rdi, frame->rsi, frame->rdx, frame->r10);
            break;
        case SYS_NET_CLOSE:
            frame->rax = (uint64_t)socket_close((int64_t)frame->rdi, proc->process_id);
            break;
        case SYS_NET_RESOLVE:
            frame->rax = (uint64_t)handle_sys_net_resolve(proc, frame->rdi, frame->rsi);
            break;
        case SYS_NET_PING:
            frame->rax = (uint64_t)handle_sys_net_ping(proc, frame->rdi, frame->rsi);
            break;
        case SYS_NET_SET_DNS:
            ipv4_set_dns_server((uint32_t)frame->rdi, (uint16_t)frame->rsi);
            frame->rax = (uint64_t)SYSCALL_OK;
            break;
        case SYS_RTC_TIME:
            frame->rax = (uint64_t)handle_sys_rtc_time(proc, frame->rdi);
            break;
        case SYS_GFX_INFO:
            frame->rax = (uint64_t)handle_sys_gfx_info(proc, frame->rdi);
            break;
        case SYS_GFX_MAP:
            frame->rax = (uint64_t)handle_sys_gfx_map(proc, frame->rdi);
            break;
        case SYS_INPUT_POLL:
            frame->rax = (uint64_t)handle_sys_input_poll(proc, frame->rdi, frame->rsi);
            break;
        case SYS_POWEROFF:
            handle_sys_poweroff();
            break;
        case SYS_FS_WRITE:
            frame->rax = (uint64_t)handle_sys_fs_write(proc, frame->rdi, frame->rsi, frame->rdx);
            break;
        case SYS_FS_MKDIR:
            frame->rax = (uint64_t)handle_sys_fs_mkdir(proc, frame->rdi);
            break;
        case SYS_FS_REMOVE:
            frame->rax = (uint64_t)handle_sys_fs_remove(proc, frame->rdi);
            break;
        default:
            frame->rax = (uint64_t)SYSCALL_ERR_NOSYS;
            break;
    }
}
