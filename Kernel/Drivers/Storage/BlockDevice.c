#include "BlockDevice.h"
#include "FreestandingRuntime.h"

#include <stddef.h>

static BlockDevice g_block_devices[MAX_BLOCK_DEVICES];
static uint64_t g_block_device_count = 0ULL;

void block_device_registry_init(void) {
    memzero(g_block_devices, sizeof(g_block_devices));
    g_block_device_count = 0ULL;
}

bool block_device_register(const BlockDevice *device) {
    if (device == NULL ||
        device->sector_size == 0U ||
        device->sector_count == 0ULL ||
        device->read_sectors == NULL ||
        g_block_device_count >= MAX_BLOCK_DEVICES) {
        return false;
    }

    g_block_devices[g_block_device_count] = *device;
    g_block_device_count++;
    return true;
}

uint64_t block_device_count(void) {
    return g_block_device_count;
}

const BlockDevice *block_device_get(uint64_t index) {
    if (index >= g_block_device_count) {
        return NULL;
    }
    return &g_block_devices[index];
}

const BlockDevice *block_device_get_primary(void) {
    return block_device_get(0ULL);
}

static bool validate_io_range(const BlockDevice *device, uint64_t lba, uint32_t sector_count, const void *buffer) {
    if (device == NULL || buffer == NULL || sector_count == 0U) {
        return false;
    }
    if (lba >= device->sector_count) {
        return false;
    }
    if ((uint64_t)sector_count > (device->sector_count - lba)) {
        return false;
    }
    return true;
}

DriverStatus block_device_read(const BlockDevice *device,
                               uint64_t lba,
                               uint32_t sector_count,
                               void *buffer) {
    if (!validate_io_range(device, lba, sector_count, buffer) || device->read_sectors == NULL) {
        return DRIVER_STATUS_INVALID_ARG;
    }
    return device->read_sectors(device, lba, sector_count, buffer);
}

DriverStatus block_device_write(const BlockDevice *device,
                                uint64_t lba,
                                uint32_t sector_count,
                                const void *buffer) {
    if (!validate_io_range(device, lba, sector_count, buffer) || device->write_sectors == NULL) {
        return DRIVER_STATUS_INVALID_ARG;
    }
    return device->write_sectors(device, lba, sector_count, buffer);
}
