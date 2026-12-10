#ifndef DOS_KERNEL_DEVICE_DRIVER_H
#define DOS_KERNEL_DEVICE_DRIVER_H

#include <stdbool.h>
#include <stdint.h>

#define MAX_REGISTERED_DRIVERS 16U

typedef enum DriverStatus {
    DRIVER_STATUS_OK = 0,
    DRIVER_STATUS_NOT_PRESENT = 1,
    DRIVER_STATUS_INIT_FAILED = 2,
    DRIVER_STATUS_INVALID_ARG = 3,
    DRIVER_STATUS_IO_ERROR = 4,
    DRIVER_STATUS_TIMEOUT = 5
} DriverStatus;

typedef struct DriverDescriptor {
    const char *name;
    const char *category;
    DriverStatus status;
    const char *detail;
} DriverDescriptor;

const char *driver_status_to_string(DriverStatus status);
void driver_registry_initialize(void);
void driver_registry_record(const char *name,
                            const char *category,
                            DriverStatus status,
                            const char *detail);
void driver_registry_log_summary(void);
uint64_t driver_registry_count(void);

#endif
