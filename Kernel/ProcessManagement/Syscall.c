#include "Syscall.h"
#include "ArchTypes.h"
#include "Cpuid.h"
#include "Gdt.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "UserProcess.h"

#include <stddef.h>

#define PTE_PRESENT_BIT  (1ULL << 0)
#define PTE_WRITABLE_BIT (1ULL << 1)
#define PTE_USER_BIT     (1ULL << 2)
#define SYSCALL_MAX_WRITE_CHUNK 4096ULL

extern void syscall_entry(void);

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

static int64_t handle_sys_write(const ActiveUserProcess *proc,
                                uint64_t fd,
                                uint64_t user_buf,
                                uint64_t length) {
    if (fd != 1ULL) {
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
        default:
            frame->rax = (uint64_t)SYSCALL_ERR_NOSYS;
            break;
    }
}
