#ifndef DOS_KERNEL_BOOT_INFO_H
#define DOS_KERNEL_BOOT_INFO_H

#include <stdbool.h>
#include <stdint.h>

#define DOS_BOOT_INFO_MAGIC     0x444F53424F4F5431ULL /* "DOSBOOT1" */
#define DOS_BOOT_INFO_VERSION   1U
#define MAX_BOOT_MEMORY_REGIONS 128U

typedef enum FirmwareKind {
    FIRMWARE_UNKNOWN = 0,
    FIRMWARE_UEFI_64 = 1,
    FIRMWARE_UEFI_32 = 2,
    FIRMWARE_BIOS = 3
} FirmwareKind;

typedef enum MemoryRegionType {
    MEMORY_REGION_USABLE = 0,
    MEMORY_REGION_RESERVED = 1,
    MEMORY_REGION_ACPI_RECLAIMABLE = 2,
    MEMORY_REGION_ACPI_NVS = 3,
    MEMORY_REGION_BAD = 4,
    MEMORY_REGION_BOOTLOADER_RECLAIMABLE = 5,
    MEMORY_REGION_KERNEL_AND_MODULES = 6,
    MEMORY_REGION_FRAMEBUFFER = 7,
    MEMORY_REGION_UNKNOWN = 8
} MemoryRegionType;

typedef struct PhysicalMemoryRegion {
    uint64_t base_address;
    uint64_t length_bytes;
    MemoryRegionType region_type;
} PhysicalMemoryRegion;

typedef struct BootInformation {
    uint64_t magic;
    uint32_t version;
    uint32_t struct_size;
    char boot_protocol_name[64];
    char bootloader_name[64];
    char bootloader_version[32];
    FirmwareKind firmware_kind;
    bool has_hhdm;
    uint64_t hhdm_offset;
    bool has_memory_map;
    uint64_t memory_map_entry_count;
    uint64_t memory_region_count;
    bool memory_regions_truncated;
    uint64_t usable_memory_bytes;
    uint64_t total_memory_bytes;
    PhysicalMemoryRegion memory_regions[MAX_BOOT_MEMORY_REGIONS];
    bool has_framebuffer;
    uint64_t framebuffer_address;
    uint64_t framebuffer_width;
    uint64_t framebuffer_height;
    uint64_t framebuffer_pitch;
    uint16_t framebuffer_bpp;
    uint8_t framebuffer_red_shift;
    uint8_t framebuffer_green_shift;
    uint8_t framebuffer_blue_shift;
    uint64_t acpi_rsdp_address;
} BootInformation;

void kernel_main(const BootInformation *boot_info);

#endif
