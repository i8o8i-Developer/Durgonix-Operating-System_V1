#ifndef DOS_KERNEL_ACPI_POWER_H
#define DOS_KERNEL_ACPI_POWER_H

#include "BootInfo.h"

void acpi_power_initialize(const BootInformation *boot_info);

__attribute__((noreturn))
void acpi_power_shutdown(void);

#endif
