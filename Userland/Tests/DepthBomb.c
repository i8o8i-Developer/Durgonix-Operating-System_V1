#include "DosUserRuntime.h"

int64_t user_main(void) {
    DosProcessStatus child;
    user_memzero(&child, sizeof(child));

    int64_t rc = dos_exec("/System/DepthBomb.elf", &child);
    if (rc < 0LL || child.launched == 0U) {
        /* Expected Bounded Kernel Rejection At MAX_USER_EXEC_DEPTH. */
        return 77;
    }

    if (child.terminated_by_fault != 0U) {
        return 99;
    }

    if (child.exit_code == 77LL) {
        return 77;
    }

    return 1;
}
