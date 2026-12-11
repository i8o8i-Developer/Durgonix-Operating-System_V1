#include "UserProcess.h"
#include "ElfLoader.h"
#include "FreestandingRuntime.h"
#include "Gdt.h"
#include "KernelHeap.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "Socket.h"
#include "Vfs.h"

#include <stddef.h>

#define USER_STACK_TOP_ADDR   0x00007FFFFFFFE000ULL
#define USER_STACK_PAGE_COUNT 4U
#define USER_KERNEL_STACK_SZ  16384U
#define MAX_ELF_FILE_BYTES    (512U * 1024U)
#define MAX_USER_EXEC_DEPTH   6U

extern int64_t user_mode_enter(uint64_t entry_rip, uint64_t user_rsp, uint64_t *out_kernel_rsp);
__attribute__((noreturn))
extern void user_return_to_kernel(uint64_t saved_kernel_rsp, int64_t exit_status);
extern uint64_t g_syscall_kernel_rsp;

static ActiveUserProcess *g_active_process = NULL;
static uint32_t g_user_exec_depth = 0U;

const ActiveUserProcess *user_process_get_active(void) {
    return g_active_process;
}

void user_process_capture_output(const char *bytes, size_t length) {
    ActiveUserProcess *proc = g_active_process;
    if (proc == NULL || bytes == NULL || length == 0U) {
        return;
    }
    size_t max_copy = (DOS_PROCESS_OUTPUT_CAP - 1U) - (size_t)proc->output_length;
    if (length > max_copy) {
        length = max_copy;
    }
    if (length > 0U) {
        memcpy(proc->output + proc->output_length, bytes, length);
        proc->output_length += (uint32_t)length;
        proc->output[proc->output_length] = '\0';
    }
}

__attribute__((noreturn))
void user_process_exit_to_kernel(int64_t exit_code) {
    ActiveUserProcess *proc = g_active_process;
    (void)vmm_switch_address_space(vmm_get_kernel_address_space());
    proc->terminated_by_fault = false;
    user_return_to_kernel(proc->kernel_return_rsp, exit_code);
}

__attribute__((noreturn))
void user_process_abort_from_fault(uint64_t vector) {
    ActiveUserProcess *proc = g_active_process;
    (void)vmm_switch_address_space(vmm_get_kernel_address_space());
    proc->terminated_by_fault = true;
    proc->fault_vector = vector;
    user_return_to_kernel(proc->kernel_return_rsp, -1LL);
}

UserProcessResult user_process_run_from_vfs(const char *elf_path, uint64_t process_id) {
    UserProcessResult result;
    memzero(&result, sizeof(result));

    if (elf_path == NULL || g_user_exec_depth >= MAX_USER_EXEC_DEPTH) {
        return result;
    }

    VfsNodeInfo info;
    if (vfs_stat(elf_path, &info) != VFS_OK ||
        info.type != VFS_NODE_FILE ||
        info.size_bytes == 0ULL ||
        info.size_bytes > MAX_ELF_FILE_BYTES) {
        return result;
    }

    void *elf_buffer = kmalloc((size_t)info.size_bytes);
    if (elf_buffer == NULL) {
        return result;
    }

    VfsFileHandle *handle = NULL;
    if (vfs_open(elf_path, VFS_OPEN_READ, &handle) != VFS_OK) {
        kfree(elf_buffer);
        return result;
    }

    size_t bytes_read = 0U;
    VfsStatus read_status = vfs_read(handle, elf_buffer, (size_t)info.size_bytes, &bytes_read);
    (void)vfs_close(handle);
    if (read_status != VFS_OK || bytes_read != (size_t)info.size_bytes) {
        kfree(elf_buffer);
        return result;
    }

    ActiveUserProcess proc;
    memzero(&proc, sizeof(proc));
    proc.process_id = process_id;

    if (!vmm_create_address_space(&proc.address_space)) {
        kfree(elf_buffer);
        return result;
    }

    ElfLoadResult load_result;
    bool loaded = elf64_load_user_image(&proc.address_space, elf_buffer, bytes_read, &load_result);
    kfree(elf_buffer);
    if (!loaded) {
        vmm_destroy_address_space(&proc.address_space);
        return result;
    }

    /* Map A Guarded 16 KiB User Stack (Leaving Page Below Stack Unmapped). */
    uint64_t stack_frames[USER_STACK_PAGE_COUNT];
    memzero(stack_frames, sizeof(stack_frames));
    uint64_t stack_bottom = USER_STACK_TOP_ADDR - ((uint64_t)USER_STACK_PAGE_COUNT * PAGE_SIZE);
    uint64_t hhdm_offset = vmm_get_hhdm_offset();

    for (uint32_t i = 0U; i < USER_STACK_PAGE_COUNT; i++) {
        uint64_t phys = pmm_allocate_frame();
        if (phys == 0ULL ||
            !vmm_map_page(&proc.address_space,
                          stack_bottom + ((uint64_t)i * PAGE_SIZE),
                          phys,
                          VMM_FLAG_USER | VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE)) {
            if (phys != 0ULL) {
                (void)pmm_free_frame(phys);
            }
            for (uint32_t j = 0U; j < i; j++) {
                (void)pmm_free_frame(stack_frames[j]);
            }
            elf64_release_loaded_frames(&load_result);
            vmm_destroy_address_space(&proc.address_space);
            return result;
        }
        memzero((void *)(uintptr_t)(hhdm_offset + phys), PAGE_SIZE);
        stack_frames[i] = phys;
    }

    void *kstack_base = kmalloc(USER_KERNEL_STACK_SZ);
    if (kstack_base == NULL) {
        for (uint32_t i = 0U; i < USER_STACK_PAGE_COUNT; i++) {
            (void)pmm_free_frame(stack_frames[i]);
        }
        elf64_release_loaded_frames(&load_result);
        vmm_destroy_address_space(&proc.address_space);
        return result;
    }

    uint64_t kstack_top = (uint64_t)(uintptr_t)kstack_base + USER_KERNEL_STACK_SZ;
    ActiveUserProcess *saved_parent = g_active_process;
    uint64_t saved_rsp0 = gdt_get_kernel_stack();
    uint64_t saved_syscall_rsp = g_syscall_kernel_rsp;

    gdt_set_kernel_stack(kstack_top);
    g_syscall_kernel_rsp = kstack_top;
    g_active_process = &proc;
    g_user_exec_depth++;

    serial_write_string("[DOS USER] Launching ELF64 Process PID=");
    serial_write_dec_u64(process_id);
    serial_write_string(" Path=");
    serial_write_string(elf_path);
    serial_write_string(" Entry=");
    serial_write_hex_u64(load_result.entry_point);
    serial_write_line("");

    (void)vmm_switch_address_space(&proc.address_space);
    int64_t exit_code = user_mode_enter(load_result.entry_point, USER_STACK_TOP_ADDR, &proc.kernel_return_rsp);
    g_user_exec_depth--;

    /* Ensure Kernel Address Space Is Active Before Releasing Child Address Space And Stacks. */
    (void)vmm_switch_address_space(vmm_get_kernel_address_space());
    socket_release_by_pid(process_id);

    kfree(kstack_base);
    for (uint32_t i = 0U; i < USER_STACK_PAGE_COUNT; i++) {
        (void)pmm_free_frame(stack_frames[i]);
    }
    elf64_release_loaded_frames(&load_result);
    vmm_destroy_address_space(&proc.address_space);

    /* Restore Parent Process Context And Address Space (Or Kernel Defaults If Top-Level). */
    g_active_process = saved_parent;
    g_syscall_kernel_rsp = saved_syscall_rsp;
    gdt_set_kernel_stack(saved_rsp0);
    if (saved_parent != NULL) {
        (void)vmm_switch_address_space(&saved_parent->address_space);
    }

    result.launched = true;
    result.terminated_by_fault = proc.terminated_by_fault;
    result.fault_vector = proc.fault_vector;
    result.exit_code = exit_code;
    result.output_length = proc.output_length;
    if (proc.output_length > 0U) {
        memcpy(result.output, proc.output, (size_t)proc.output_length + 1U);
    }
    return result;
}
