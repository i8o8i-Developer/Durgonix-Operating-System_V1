#include "DosUserRuntime.h"

int64_t user_main(void) {
    user_println("[USER FAULT ELF] Attempting Illegal Kernel Memory Access From Ring 3...");

    volatile uint64_t *kernel_ptr = (volatile uint64_t *)0xFFFFFFFF80000000ULL;
    *kernel_ptr = 0xBADULL;

    return 99;
}
