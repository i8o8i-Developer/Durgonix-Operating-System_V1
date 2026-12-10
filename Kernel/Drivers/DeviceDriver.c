#include "DeviceDriver.h"
#include "FreestandingRuntime.h"
#include "Serial.h"

#include <stddef.h>

static DriverDescriptor g_drivers[MAX_REGISTERED_DRIVERS];
static uint64_t g_driver_count = 0ULL;

const char *driver_status_to_string(DriverStatus status) {
    switch (status) {
        case DRIVER_STATUS_OK:
            return "OK";
        case DRIVER_STATUS_NOT_PRESENT:
            return "Not Present";
        case DRIVER_STATUS_INIT_FAILED:
            return "Init Failed";
        case DRIVER_STATUS_INVALID_ARG:
            return "Invalid Argument";
        case DRIVER_STATUS_IO_ERROR:
            return "I/O Error";
        case DRIVER_STATUS_TIMEOUT:
            return "Timeout";
        default:
            return "Unknown";
    }
}

void driver_registry_initialize(void) {
    memzero(g_drivers, sizeof(g_drivers));
    g_driver_count = 0ULL;
}

void driver_registry_record(const char *name,
                            const char *category,
                            DriverStatus status,
                            const char *detail) {
    if (name == NULL) {
        return;
    }

    if (g_driver_count < MAX_REGISTERED_DRIVERS) {
        DriverDescriptor *desc = &g_drivers[g_driver_count];
        desc->name = name;
        desc->category = (category != NULL) ? category : "General";
        desc->status = status;
        desc->detail = (detail != NULL) ? detail : "";
        g_driver_count++;
    }

    serial_write_string("[DOS DRIVER] ");
    serial_write_string(name);
    serial_write_string(" [");
    serial_write_string((category != NULL) ? category : "General");
    serial_write_string("] -> ");
    serial_write_string(driver_status_to_string(status));
    if (detail != NULL && detail[0] != '\0') {
        serial_write_string(" (");
        serial_write_string(detail);
        serial_write_string(")");
    }
    serial_write_line("");
}

void driver_registry_log_summary(void) {
    serial_write_string("[DOS DRIVER] Registered Drivers: ");
    serial_write_dec_u64(g_driver_count);
    serial_write_line("");
}

uint64_t driver_registry_count(void) {
    return g_driver_count;
}
