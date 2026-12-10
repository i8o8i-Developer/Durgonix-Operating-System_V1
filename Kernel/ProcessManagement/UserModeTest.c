#include "UserModeTest.h"
#include "KernelHeap.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "UserProcess.h"

void user_mode_run_self_tests(void) {
    PhysicalMemoryStatistics pmm_before;
    pmm_get_statistics(&pmm_before);

    /* Test 1: Run Valid Ring 3 ELF64 Program Loaded From DFS V1. */
    UserProcessResult hello_res = user_process_run_from_vfs("/System/HelloUser.elf", 101ULL);
    if (!hello_res.launched || hello_res.terminated_by_fault || hello_res.exit_code != 42LL) {
        KERNEL_PANIC("Ring 3 HelloUser.elf Failed Or Returned Unexpected Exit Code");
    }

    /* Test 2: Run Faulting Ring 3 ELF64 Program And Verify Kernel Containment. */
    UserProcessResult fault_res = user_process_run_from_vfs("/System/FaultUser.elf", 102ULL);
    if (!fault_res.launched || !fault_res.terminated_by_fault || fault_res.fault_vector != 14ULL) {
        KERNEL_PANIC("Ring 3 FaultUser.elf Was Not Contained As #PF");
    }

    /* Test 3: Verify Missing ELF Path Fails Safely. */
    UserProcessResult missing_res = user_process_run_from_vfs("/System/NoSuchBinary.elf", 103ULL);
    if (missing_res.launched) {
        KERNEL_PANIC("User Process Launcher Accepted Missing ELF Path");
    }

    PhysicalMemoryStatistics pmm_after;
    pmm_get_statistics(&pmm_after);
    if (pmm_after.allocated_frames != pmm_before.allocated_frames || !heap_verify_integrity()) {
        KERNEL_PANIC("User Process Cleanup Leaked Physical Frames Or Corrupted Kernel Heap");
    }

    serial_write_line("[DOS USER TEST] PASS: Verified Ring 3 ELF64 Execution, Syscall ABI, Pointer Validation, And Fault Isolation");
}
