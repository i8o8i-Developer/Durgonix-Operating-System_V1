#include "Framebuffer.h"
#include "FreestandingRuntime.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"

#include <stddef.h>

static FramebufferInfo g_fb_info;

static uint64_t find_framebuffer_phys_from_memmap(const BootInformation *boot_info,
                                                  uint64_t min_bytes) {
    if (boot_info == NULL || !boot_info->has_memory_map) {
        return 0ULL;
    }
    for (uint64_t i = 0ULL; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *reg = &boot_info->memory_regions[i];
        if (reg->region_type == MEMORY_REGION_FRAMEBUFFER && reg->length_bytes >= min_bytes) {
            return reg->base_address;
        }
    }
    return 0ULL;
}

DriverStatus framebuffer_driver_init(const BootInformation *boot_info) {
    memzero(&g_fb_info, sizeof(g_fb_info));

    if (boot_info == NULL || !boot_info->has_framebuffer) {
        driver_registry_record("Linear Framebuffer",
                               "Graphics",
                               DRIVER_STATUS_NOT_PRESENT,
                               "No Firmware Framebuffer Reported");
        return DRIVER_STATUS_NOT_PRESENT;
    }

    if (boot_info->framebuffer_bpp != 32U ||
        boot_info->framebuffer_width == 0ULL ||
        boot_info->framebuffer_height == 0ULL ||
        boot_info->framebuffer_pitch < (boot_info->framebuffer_width * 4ULL) ||
        boot_info->framebuffer_address == 0ULL) {
        driver_registry_record("Linear Framebuffer",
                               "Graphics",
                               DRIVER_STATUS_INIT_FAILED,
                               "Unsupported Pixel Format Or Geometry");
        return DRIVER_STATUS_INIT_FAILED;
    }

    uint64_t size_bytes = boot_info->framebuffer_pitch * boot_info->framebuffer_height;
    uint64_t phys_base = 0ULL;
    if (boot_info->has_hhdm && boot_info->framebuffer_address >= boot_info->hhdm_offset) {
        phys_base = boot_info->framebuffer_address - boot_info->hhdm_offset;
    } else {
        phys_base = find_framebuffer_phys_from_memmap(boot_info, size_bytes);
    }

    if (phys_base == 0ULL || (phys_base & (PAGE_SIZE - 1ULL)) != 0ULL) {
        driver_registry_record("Linear Framebuffer",
                               "Graphics",
                               DRIVER_STATUS_INIT_FAILED,
                               "Unable To Determine Aligned Physical Base");
        return DRIVER_STATUS_INIT_FAILED;
    }

    g_fb_info.available = true;
    g_fb_info.physical_base = phys_base;
    g_fb_info.virtual_base = boot_info->framebuffer_address;
    g_fb_info.width = boot_info->framebuffer_width;
    g_fb_info.height = boot_info->framebuffer_height;
    g_fb_info.pitch = boot_info->framebuffer_pitch;
    g_fb_info.size_bytes = size_bytes;
    g_fb_info.bpp = boot_info->framebuffer_bpp;
    g_fb_info.red_shift = boot_info->framebuffer_red_shift;
    g_fb_info.green_shift = boot_info->framebuffer_green_shift;
    g_fb_info.blue_shift = boot_info->framebuffer_blue_shift;

    serial_write_string("[DOS GFX] Linear Framebuffer Ready ");
    serial_write_dec_u64(g_fb_info.width);
    serial_write_char('x');
    serial_write_dec_u64(g_fb_info.height);
    serial_write_string(" @ ");
    serial_write_dec_u64(g_fb_info.bpp);
    serial_write_string(" bpp Phys=");
    serial_write_hex_u64(g_fb_info.physical_base);
    serial_write_line("");

    driver_registry_record("Linear Framebuffer",
                           "Graphics",
                           DRIVER_STATUS_OK,
                           "32-BPP UEFI/GOP Linear Memory");
    return DRIVER_STATUS_OK;
}

bool framebuffer_is_available(void) {
    return g_fb_info.available;
}

void framebuffer_get_info(FramebufferInfo *out_info) {
    if (out_info != NULL) {
        *out_info = g_fb_info;
    }
}

#define USER_FB_CEILING 0x00007FFFFFFF0000ULL

bool framebuffer_map_for_user(AddressSpace *target_space, uint64_t user_vaddr) {
    if (!g_fb_info.available || target_space == NULL ||
        (user_vaddr & (PAGE_SIZE - 1ULL)) != 0ULL ||
        user_vaddr < 0x0000100000000000ULL ||
        user_vaddr >= USER_FB_CEILING) {
        return false;
    }

    if (g_fb_info.size_bytes == 0ULL || g_fb_info.size_bytes > (UINT64_MAX - (PAGE_SIZE - 1ULL))) {
        return false;
    }
    uint64_t aligned_bytes = (g_fb_info.size_bytes + PAGE_SIZE - 1ULL) & ~(PAGE_SIZE - 1ULL);
    if (aligned_bytes > (USER_FB_CEILING - user_vaddr)) {
        return false;
    }
    uint64_t page_count = aligned_bytes / PAGE_SIZE;

    bool already_mapped = true;
    for (uint64_t i = 0ULL; i < page_count; i++) {
        uint64_t phys = 0ULL;
        if (!vmm_translate(target_space, user_vaddr + (i * PAGE_SIZE), &phys, NULL) ||
            phys != (g_fb_info.physical_base + (i * PAGE_SIZE))) {
            already_mapped = false;
            break;
        }
    }
    if (already_mapped) {
        return true;
    }

    for (uint64_t i = 0ULL; i < page_count; i++) {
        uint64_t offset = i * PAGE_SIZE;
        if (!vmm_map_page(target_space,
                          user_vaddr + offset,
                          g_fb_info.physical_base + offset,
                          VMM_FLAG_USER | VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE | VMM_FLAG_NO_CACHE)) {
            for (uint64_t rollback = 0ULL; rollback < i; rollback++) {
                uint64_t unmapped = 0ULL;
                (void)vmm_unmap_page(target_space, user_vaddr + (rollback * PAGE_SIZE), &unmapped);
            }
            return false;
        }
    }

    return true;
}
