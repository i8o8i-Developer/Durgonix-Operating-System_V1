#ifndef DOS_KERNEL_BOOT_INFO_H
#define DOS_KERNEL_BOOT_INFO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum FirmwareKind {
    FIRMWARE_UNKNOWN = 0,
    FIRMWARE_UEFI_64 = 1,
    FIRMWARE_UEFI_32 = 2,
    FIRMWARE_BIOS = 3
} FirmwareKind;

typedef struct BootInformation {
    const char *boot_protocol_name;
    const char *bootloader_name;
    const char *bootloader_version;
    FirmwareKind firmware_kind;
    bool has_hhdm;
    uint64_t hhdm_offset;
    bool has_memory_map;
    uint64_t memory_map_entry_count;
    uint64_t usable_memory_bytes;
    uint64_t total_memory_bytes;
    bool has_framebuffer;
    uint64_t framebuffer_width;
    uint64_t framebuffer_height;
    uint16_t framebuffer_bpp;
} BootInformation;

void kernel_main(const BootInformation *boot_info);

#endif
