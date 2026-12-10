#ifndef DOS_KERNEL_PANIC_H
#define DOS_KERNEL_PANIC_H

#include <stdint.h>

__attribute__((noreturn))
void kernel_panic(const char *reason, const char *file_path, uint32_t line_number);

#define KERNEL_PANIC(reason) kernel_panic((reason), __FILE__, (uint32_t)__LINE__)

#endif
