#include <stdint.h>

#define SYS_WRITE 2ULL

extern int64_t user_syscall3(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2);

int64_t user_main(void) {
    const char *msg = "[USER FAULT ELF] Attempting Illegal Kernel Memory Access From Ring 3...\n";
    (void)user_syscall3(SYS_WRITE, 1ULL, (uint64_t)(uintptr_t)msg, 72ULL);

    volatile uint64_t *kernel_ptr = (volatile uint64_t *)0xFFFFFFFF80000000ULL;
    *kernel_ptr = 0xBADULL;

    return 99;
}
