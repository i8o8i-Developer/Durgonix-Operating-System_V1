#ifndef DOS_KERNEL_PHYSICAL_MEMORY_TEST_H
#define DOS_KERNEL_PHYSICAL_MEMORY_TEST_H

#include "BootInfo.h"

void pmm_run_self_tests(const BootInformation *boot_info);

#endif
