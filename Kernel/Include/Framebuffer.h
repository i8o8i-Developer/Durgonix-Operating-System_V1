#ifndef DOS_KERNEL_FRAMEBUFFER_H
#define DOS_KERNEL_FRAMEBUFFER_H

#include "BootInfo.h"
#include "DeviceDriver.h"
#include "VirtualMemoryManager.h"

#include <stdbool.h>
#include <stdint.h>

#define USER_FRAMEBUFFER_VIRTUAL_BASE 0x0000400000000000ULL

typedef struct FramebufferInfo {
    bool available;
    uint64_t physical_base;
    uint64_t virtual_base;
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    uint64_t size_bytes;
    uint16_t bpp;
    uint8_t red_shift;
    uint8_t green_shift;
    uint8_t blue_shift;
} FramebufferInfo;

DriverStatus framebuffer_driver_init(const BootInformation *boot_info);
bool framebuffer_is_available(void);
void framebuffer_get_info(FramebufferInfo *out_info);
bool framebuffer_map_for_user(AddressSpace *target_space, uint64_t user_vaddr);

#endif
