#define LIMINE_API_REVISION 3

#include "limine.h"
#include "BootInfo.h"
#include "FreestandingRuntime.h"
#include "LimineAdapter.h"
#include "Panic.h"
#include "Serial.h"

#include <stddef.h>
#include <stdint.h>

/*
 * Markers And Requests Are Placed In Dedicated Sections So Linker.ld Preserves
 * Their Exact Ordering Regardless Of Compiler Section Or Variable Reordering.
 */
__attribute__((used, section(".limine_requests_start")))
static volatile LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests")))
static volatile LIMINE_BASE_REVISION(3);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_bootloader_info_request bootloader_info_request = {
    .id = LIMINE_BOOTLOADER_INFO_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_firmware_type_request firmware_type_request = {
    .id = LIMINE_FIRMWARE_TYPE_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST,
    .revision = 0,
    .response = NULL
};

__attribute__((used, section(".limine_requests_end")))
static volatile LIMINE_REQUESTS_END_MARKER;

static BootInformation g_boot_info;

static FirmwareKind translate_firmware_type(uint64_t limine_firmware) {
    switch (limine_firmware) {
        case LIMINE_FIRMWARE_TYPE_UEFI64:
            return FIRMWARE_UEFI_64;
        case LIMINE_FIRMWARE_TYPE_UEFI32:
            return FIRMWARE_UEFI_32;
        case LIMINE_FIRMWARE_TYPE_X86BIOS:
            return FIRMWARE_BIOS;
        default:
            return FIRMWARE_UNKNOWN;
    }
}

static MemoryRegionType translate_memory_region_type(uint64_t limine_type) {
    switch (limine_type) {
        case LIMINE_MEMMAP_USABLE:
            return MEMORY_REGION_USABLE;
        case LIMINE_MEMMAP_RESERVED:
            return MEMORY_REGION_RESERVED;
        case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
            return MEMORY_REGION_ACPI_RECLAIMABLE;
        case LIMINE_MEMMAP_ACPI_NVS:
            return MEMORY_REGION_ACPI_NVS;
        case LIMINE_MEMMAP_BAD_MEMORY:
            return MEMORY_REGION_BAD;
        case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
            return MEMORY_REGION_BOOTLOADER_RECLAIMABLE;
        case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES:
            return MEMORY_REGION_KERNEL_AND_MODULES;
        case LIMINE_MEMMAP_FRAMEBUFFER:
            return MEMORY_REGION_FRAMEBUFFER;
        default:
            return MEMORY_REGION_UNKNOWN;
    }
}

void limine_adapter_start(void) {
    /* Initialize COM1 Early So Boot-Protocol Validation Failures Are Diagnosable. */
    (void)serial_initialize();

    if (!LIMINE_BASE_REVISION_SUPPORTED) {
        KERNEL_PANIC("Bootloader Does Not Support Requested Limine Base Revision 3");
    }

    memset(&g_boot_info, 0, sizeof(g_boot_info));
    g_boot_info.boot_protocol_name = "Limine Boot Protocol (Temporary Stage A)";
    g_boot_info.bootloader_name = "Unknown";
    g_boot_info.bootloader_version = "Unknown";
    g_boot_info.firmware_kind = FIRMWARE_UNKNOWN;

    struct limine_bootloader_info_response *info_resp = bootloader_info_request.response;
    if (info_resp != NULL) {
        if (info_resp->name != NULL) {
            g_boot_info.bootloader_name = info_resp->name;
        }
        if (info_resp->version != NULL) {
            g_boot_info.bootloader_version = info_resp->version;
        }
    }

    struct limine_firmware_type_response *fw_resp = firmware_type_request.response;
    if (fw_resp != NULL) {
        g_boot_info.firmware_kind = translate_firmware_type(fw_resp->firmware_type);
    }

    struct limine_hhdm_response *hhdm_resp = hhdm_request.response;
    if (hhdm_resp != NULL) {
        g_boot_info.has_hhdm = true;
        g_boot_info.hhdm_offset = hhdm_resp->offset;
    }

    struct limine_memmap_response *memmap_resp = memmap_request.response;
    if (memmap_resp != NULL && memmap_resp->entries != NULL) {
        g_boot_info.has_memory_map = true;
        g_boot_info.memory_map_entry_count = memmap_resp->entry_count;

        for (uint64_t i = 0; i < memmap_resp->entry_count; i++) {
            const struct limine_memmap_entry *entry = memmap_resp->entries[i];
            if (entry == NULL) {
                continue;
            }

            MemoryRegionType region_type = translate_memory_region_type(entry->type);

            if (g_boot_info.memory_region_count < MAX_BOOT_MEMORY_REGIONS) {
                PhysicalMemoryRegion *region = &g_boot_info.memory_regions[g_boot_info.memory_region_count];
                region->base_address = entry->base;
                region->length_bytes = entry->length;
                region->region_type = region_type;
                g_boot_info.memory_region_count++;
            } else {
                g_boot_info.memory_regions_truncated = true;
            }

            if (UINT64_MAX - g_boot_info.total_memory_bytes >= entry->length) {
                g_boot_info.total_memory_bytes += entry->length;
            } else {
                g_boot_info.total_memory_bytes = UINT64_MAX;
            }

            if (region_type == MEMORY_REGION_USABLE) {
                if (UINT64_MAX - g_boot_info.usable_memory_bytes >= entry->length) {
                    g_boot_info.usable_memory_bytes += entry->length;
                } else {
                    g_boot_info.usable_memory_bytes = UINT64_MAX;
                }
            }
        }
    }

    struct limine_framebuffer_response *fb_resp = framebuffer_request.response;
    if (fb_resp != NULL && fb_resp->framebuffer_count > 0 && fb_resp->framebuffers != NULL) {
        const struct limine_framebuffer *fb = fb_resp->framebuffers[0];
        if (fb != NULL) {
            g_boot_info.has_framebuffer = true;
            g_boot_info.framebuffer_address = (uint64_t)(uintptr_t)fb->address;
            g_boot_info.framebuffer_width = fb->width;
            g_boot_info.framebuffer_height = fb->height;
            g_boot_info.framebuffer_pitch = fb->pitch;
            g_boot_info.framebuffer_bpp = fb->bpp;
            g_boot_info.framebuffer_red_shift = fb->red_mask_shift;
            g_boot_info.framebuffer_green_shift = fb->green_mask_shift;
            g_boot_info.framebuffer_blue_shift = fb->blue_mask_shift;
        }
    }

    kernel_main(&g_boot_info);
    KERNEL_PANIC("kernel_main Returned Unexpectedly");
}
