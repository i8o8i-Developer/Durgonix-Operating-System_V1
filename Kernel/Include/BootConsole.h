#ifndef DOS_KERNEL_BOOT_CONSOLE_H
#define DOS_KERNEL_BOOT_CONSOLE_H

#include "BootInfo.h"

#include <stdbool.h>

void boot_console_init(const BootInformation *boot_info);
void boot_console_set_enabled(bool enabled);
void boot_console_write_char(char ch);

#endif
