#ifndef DOS_KERNEL_SERIAL_H
#define DOS_KERNEL_SERIAL_H

#include <stdbool.h>
#include <stdint.h>

#define COM1_BASE_PORT 0x3F8U

bool serial_initialize(void);
bool serial_is_initialized(void);
void serial_write_char(char character);
void serial_write_string(const char *text);
void serial_write_line(const char *text);
void serial_write_hex_u64(uint64_t value);
void serial_write_dec_u64(uint64_t value);

#endif
