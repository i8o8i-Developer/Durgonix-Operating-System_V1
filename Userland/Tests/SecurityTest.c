#include "DosUserRuntime.h"

typedef struct GuardedDirList {
    DosDirEntry entries[2];
    uint64_t canary_before;
    uint64_t canary_after;
} GuardedDirList;

int64_t user_main(void) {
    /* 1. Verify SYS_FS_LIST Strict Entry Clamping & Zero Adjacent Buffer Corruption. */
    struct {
        DosDirEntry single[1];
        uint64_t guard_word;
    } list_probe;
    user_memzero(&list_probe, sizeof(list_probe));
    list_probe.guard_word = 0xCAFEBABEDEADBEEFULL;

    int64_t listed_one = dos_fs_list("/", list_probe.single, 1U);
    if (listed_one != 1LL || list_probe.guard_word != 0xCAFEBABEDEADBEEFULL) {
        user_println("[USER SECURITY TEST] FAIL: SYS_FS_LIST Clamping Or Canary Corrupted");
        return 11;
    }

    if (dos_fs_list("/", list_probe.single, 0U) != SYSCALL_ERR_INVALID_ARG) {
        user_println("[USER SECURITY TEST] FAIL: SYS_FS_LIST Zero Count Expected SYSCALL_ERR_INVALID_ARG");
        return 12;
    }

    if (dos_fs_list("/", (DosDirEntry *)0xFFFFFFFF80000000ULL, 2U) >= 0LL ||
        dos_fs_list((const char *)0x0000800000000000ULL, list_probe.single, 1U) >= 0LL) {
        user_println("[USER SECURITY TEST] FAIL: SYS_FS_LIST Accepted Kernel Or Non-Canonical Pointer");
        return 13;
    }

    /* 2. Verify Kernel/Non-Canonical/Split-Boundary Pointer Rejections Across Syscalls. */
    const uint64_t bad_addrs[4] = {
        0ULL,
        0x00007FFFFFFFFFF0ULL,
        0x0000800000000000ULL,
        0xFFFFFFFF80000000ULL
    };
    for (size_t i = 0U; i < 4U; i++) {
        if (dos_write(1ULL, (const void *)bad_addrs[i], 32U) >= 0LL ||
            dos_meminfo((DosMemInfo *)bad_addrs[i]) >= 0LL ||
            dos_rtc_time((DosRtcTime *)bad_addrs[i]) >= 0LL ||
            dos_gfx_info((DosFramebufferInfo *)bad_addrs[i]) >= 0LL ||
            dos_gfx_map((DosFramebufferInfo *)bad_addrs[i]) >= 0LL) {
            user_println("[USER SECURITY TEST] FAIL: Syscall Accepted Invalid User Buffer Address");
            return 14;
        }
    }

    /* 3. Verify Bounded Nested SYS_EXEC Recursion Rejects Stack Exhaustion Cleanly. */
    DosProcessStatus depth_res;
    user_memzero(&depth_res, sizeof(depth_res));
    if (dos_exec("/System/DepthBomb.elf", &depth_res) != SYSCALL_OK ||
        depth_res.launched == 0U ||
        depth_res.terminated_by_fault != 0U ||
        depth_res.exit_code != 77LL) {
        user_println("[USER SECURITY TEST] FAIL: Bounded SYS_EXEC Recursion Test Failed");
        return 15;
    }

    user_println("[USER SECURITY TEST] PASS: Verified Syscall Bounds, Guard Page Isolation, And Exec Depth Cap");
    return 0;
}
