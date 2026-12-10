#ifndef DOS_KERNEL_BLOCK_DEVICE_H
#define DOS_KERNEL_BLOCK_DEVICE_H

#include "DeviceDriver.h"

#include <stdbool.h>
#include <stdint.h>

#define BLOCK_SECTOR_SIZE       512U
#define MAX_BLOCK_DEVICES       8U
#define BLOCK_DEVICE_NAME_LEN   32U
#define BLOCK_DEVICE_MODEL_LEN  48U

typedef struct BlockDevice BlockDevice;

typedef DriverStatus (*BlockReadFn)(const BlockDevice *device,
                                    uint64_t lba,
                                    uint32_t sector_count,
                                    void *buffer);

typedef DriverStatus (*BlockWriteFn)(const BlockDevice *device,
                                     uint64_t lba,
                                     uint32_t sector_count,
                                     const void *buffer);

struct BlockDevice {
    char name[BLOCK_DEVICE_NAME_LEN];
    char model[BLOCK_DEVICE_MODEL_LEN];
    uint32_t sector_size;
    uint64_t sector_count;
    void *driver_context;
    BlockReadFn read_sectors;
    BlockWriteFn write_sectors;
};

void block_device_registry_init(void);
bool block_device_register(const BlockDevice *device);
uint64_t block_device_count(void);
const BlockDevice *block_device_get(uint64_t index);
const BlockDevice *block_device_get_primary(void);
DriverStatus block_device_read(const BlockDevice *device,
                               uint64_t lba,
                               uint32_t sector_count,
                               void *buffer);
DriverStatus block_device_write(const BlockDevice *device,
                                uint64_t lba,
                                uint32_t sector_count,
                                const void *buffer);

#endif
