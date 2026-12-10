#include "Panic.h"
#include "CpuControl.h"
#include "Serial.h"

#include <stddef.h>

__attribute__((noreturn))
void kernel_panic(const char *reason, const char *file_path, uint32_t line_number) {
    cpu_disable_interrupts();

    if (!serial_is_initialized()) {
        (void)serial_initialize();
    }

    serial_write_line("");
    serial_write_line("========================================");
    serial_write_line("[DOS PANIC] UNRECOVERABLE KERNEL ERROR");
    serial_write_line("========================================");
    serial_write_string("Reason: ");
    serial_write_line((reason != NULL) ? reason : "Unspecified");
    serial_write_string("Source: ");
    serial_write_string((file_path != NULL) ? file_path : "Unknown");
    serial_write_string(":");
    serial_write_dec_u64((uint64_t)line_number);
    serial_write_line("");
    serial_write_line("[DOS PANIC] System Halted.");

    cpu_halt_forever();
}
