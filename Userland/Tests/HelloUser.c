#include "DosUserRuntime.h"

int64_t user_main(void) {
    uint16_t cs_val = 0U;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs_val));
    if ((cs_val & 3U) != 3U) {
        return 10;
    }

    if (dos_abi_version() != (int64_t)DOS_SYSCALL_ABI_VERSION) {
        return 11;
    }

    int64_t pid = dos_getpid();
    if (pid <= 0LL) {
        return 12;
    }

    const char *msg = "[USER ELF] Hello From Ring 3 User Space!\n";
    int64_t written = user_print(msg);
    if (written != (int64_t)user_strlen(msg)) {
        return 13;
    }

    /* Kernel Address Must Be Rejected By Syscall Pointer Validation. */
    if (dos_write(1ULL, (const void *)0xFFFFFFFF80000000ULL, 16U) >= 0LL) {
        return 14;
    }

    /* Unmapped User Address Must Also Be Rejected Cleanly. */
    if (dos_write(1ULL, (const void *)0x0000000012345000ULL, 16U) >= 0LL) {
        return 15;
    }

    dos_exit(42LL);
    return 16;
}
