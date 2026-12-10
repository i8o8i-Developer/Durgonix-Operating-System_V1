#include <stdint.h>

#define SYS_ABI_VERSION 0ULL
#define SYS_GETPID      1ULL
#define SYS_WRITE       2ULL
#define SYS_EXIT        3ULL

extern int64_t user_syscall3(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2);

static uint64_t user_str_len(const char *text) {
    uint64_t len = 0ULL;
    while (text[len] != '\0') {
        len++;
    }
    return len;
}

static int64_t user_print(const char *text) {
    return user_syscall3(SYS_WRITE, 1ULL, (uint64_t)(uintptr_t)text, user_str_len(text));
}

int64_t user_main(void) {
    uint16_t cs_val = 0U;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs_val));
    if ((cs_val & 3U) != 3U) {
        return 10;
    }

    int64_t abi = user_syscall3(SYS_ABI_VERSION, 0ULL, 0ULL, 0ULL);
    if (abi != 1LL) {
        return 11;
    }

    int64_t pid = user_syscall3(SYS_GETPID, 0ULL, 0ULL, 0ULL);
    if (pid != 101LL) {
        return 12;
    }

    const char *msg = "[USER ELF] Hello From Ring 3 User Space!\n";
    int64_t written = user_print(msg);
    if (written != (int64_t)user_str_len(msg)) {
        return 13;
    }

    /* Kernel Address Must Be Rejected By Syscall Pointer Validation. */
    if (user_syscall3(SYS_WRITE, 1ULL, 0xFFFFFFFF80000000ULL, 16ULL) >= 0LL) {
        return 14;
    }

    /* Unmapped User Address Must Also Be Rejected Cleanly. */
    if (user_syscall3(SYS_WRITE, 1ULL, 0x0000000012345000ULL, 16ULL) >= 0LL) {
        return 15;
    }

    user_syscall3(SYS_EXIT, 42ULL, 0ULL, 0ULL);
    return 16;
}
