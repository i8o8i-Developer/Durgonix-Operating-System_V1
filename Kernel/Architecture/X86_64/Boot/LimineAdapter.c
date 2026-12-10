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
 * Markers and requests are placed in dedicated sections so Linker.ld preserves
 * their exact ordering regardless of compiler section or variable reordering.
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

void limine_adapter_start(void) {
    /* Initialize COM1 early so boot-protocol validation failures are diagnosable. */
    (void)serial_initialize();

    if (!LIMINE_BASE_REVISION_SUPPORTED) {
        KERNEL_PANIC("Bootloader does not support requested Limine base revision 3");
    }

    BootInformation boot_info;
    memset(&boot_info, 0, sizeof(boot_info));
    boot_info.boot_protocol_name = "Limine Boot Protocol (Temporary Stage A)";
    boot_info.bootloader_name = "Unknown";
    boot_info.bootloader_version = "Unknown";
    boot_info.firmware_kind = FIRMWARE_UNKNOWN;

    struct limine_bootloader_info_response *info_resp = bootloader_info_request.response;
    if (info_resp != NULL) {
        if (info_resp->name != NULL) {
            boot_info.bootloader_name = info_resp->name;
        }
        if (info_resp->version != NULL) {
            boot_info.bootloader_version = info_resp->version;
        }
    }

    struct limine_firmware_type_response *fw_resp = firmware_type_request.response;
    if (fw_resp != NULL) {
        boot_info.firmware_kind = translate_firmware_type(fw_resp->firmware_type);
    }

    struct limine_hhdm_response *hhdm_resp = hhdm_request.response;
    if (hhdm_resp != NULL) {
        boot_info.has_hhdm = true;
        boot_info.hhdm_offset = hhdm_resp->offset;
    }

    struct limine_memmap_response *memmap_resp = memmap_request.response;
    if (memmap_resp != NULL && memmap_resp->entries != NULL) {
        boot_info.has_memory_map = true;
        boot_info.memory_map_entry_count = memmap_resp->entry_count;

        for (uint64_t i = 0; i < memmap_resp->entry_count; i++) {
            const struct limine_memmap_entry *entry = memmap_resp->entries[i];
            if (entry == NULL) {
                continue;
            }

            if (UINT64_MAX - boot_info.total_memory_bytes >= entry->length) {
                boot_info.total_memory_bytes += entry->length;
            } else {
                boot_info.total_memory_bytes = UINT64_MAX;
            }

            if (entry->type == LIMINE_MEMMAP_USABLE) {
                if (UINT64_MAX - boot_info.usable_memory_bytes >= entry->length) {
                    boot_info.usable_memory_bytes += entry->length;
                } else {
                    boot_info.usable_memory_bytes = UINT64_MAX;
                }
            }
        }
    }

    struct limine_framebuffer_response *fb_resp = framebuffer_request.response;
    if (fb_resp != NULL && fb_resp->framebuffer_count > 0 && fb_resp->framebuffers != NULL) {
        const struct limine_framebuffer *fb = fb_resp->framebuffers[0];
        if (fb != NULL) {
            boot_info.has_framebuffer = true;
            boot_info.framebuffer_width = fb->width;
            boot_info.framebuffer_height = fb->height;
            boot_info.framebuffer_bpp = fb->bpp;
        }
    }

    kernel_main(&boot_info);
    KERNEL_PANIC("kernel_main returned unexpectedly");
}
