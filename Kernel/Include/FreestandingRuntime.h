#ifndef DOS_KERNEL_FREESTANDING_RUNTIME_H
#define DOS_KERNEL_FREESTANDING_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

void *memcpy(void *restrict destination, const void *restrict source, size_t byte_count);
void *memset(void *destination, int value, size_t byte_count);
void *memmove(void *destination, const void *source, size_t byte_count);
int memcmp(const void *left_buffer, const void *right_buffer, size_t byte_count);
size_t cstr_length(const char *text);

#endif
