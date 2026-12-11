#include "PhysicalMemoryManager.h"
#include "FreestandingRuntime.h"
#include "Panic.h"
#include "Serial.h"
#include "Spinlock.h"

#include <stddef.h>

static const BootInformation *g_boot_info = NULL;
static uint8_t *g_bitmap = NULL;
static uint8_t *g_reserved_bitmap = NULL;
static uint64_t g_bitmap_phys_base = 0ULL;
static uint64_t g_bitmap_size_bytes = 0ULL;
static uint64_t g_bitmap_total_bytes = 0ULL;
static Spinlock g_pmm_lock = SPINLOCK_INIT;
static uint64_t g_total_frames = 0ULL;
static uint64_t g_free_frames = 0ULL;
static uint64_t g_allocated_frames = 0ULL;
static uint64_t g_reserved_frames = 0ULL;
static uint64_t g_highest_managed_address = 0ULL;
static uint64_t g_next_search_frame = 1ULL;
static bool g_pmm_initialized = false;

static uint64_t align_up_u64(uint64_t value, uint64_t alignment) {
    uint64_t mask = alignment - 1ULL;
    if (value > UINT64_MAX - mask) {
        return UINT64_MAX & ~mask;
    }
    return (value + mask) & ~mask;
}

static uint64_t align_down_u64(uint64_t value, uint64_t alignment) {
    return value & ~(alignment - 1ULL);
}

static uint64_t safe_region_end(const PhysicalMemoryRegion *region) {
    if (region->length_bytes > UINT64_MAX - region->base_address) {
        return UINT64_MAX;
    }
    return region->base_address + region->length_bytes;
}

static bool ranges_overlap(uint64_t a_start, uint64_t a_end, uint64_t b_start, uint64_t b_end) {
    return (a_start < b_end) && (b_start < a_end);
}

static bool bitmap_test_bit(uint64_t frame_index) {
    uint64_t byte_index = frame_index >> 3U;
    uint8_t bit_mask = (uint8_t)(1U << (frame_index & 7ULL));
    return (g_bitmap[byte_index] & bit_mask) != 0U;
}

static void bitmap_set_bit(uint64_t frame_index) {
    uint64_t byte_index = frame_index >> 3U;
    uint8_t bit_mask = (uint8_t)(1U << (frame_index & 7ULL));
    g_bitmap[byte_index] |= bit_mask;
}

static void bitmap_clear_bit(uint64_t frame_index) {
    uint64_t byte_index = frame_index >> 3U;
    uint8_t bit_mask = (uint8_t)(1U << (frame_index & 7ULL));
    g_bitmap[byte_index] &= (uint8_t)(~bit_mask);
}

static bool span_overlaps_non_usable_region(const BootInformation *boot_info,
                                            uint64_t span_start,
                                            uint64_t span_end) {
    for (uint64_t i = 0; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *region = &boot_info->memory_regions[i];
        if (region->region_type == MEMORY_REGION_USABLE || region->length_bytes == 0ULL) {
            continue;
        }
        uint64_t region_start = align_down_u64(region->base_address, PAGE_SIZE);
        uint64_t region_end = align_up_u64(safe_region_end(region), PAGE_SIZE);
        if (ranges_overlap(span_start, span_end, region_start, region_end)) {
            return true;
        }
    }
    return false;
}

static uint64_t find_bitmap_physical_base(const BootInformation *boot_info, uint64_t required_bytes) {
    for (uint64_t i = 0; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *region = &boot_info->memory_regions[i];
        if (region->region_type != MEMORY_REGION_USABLE || region->length_bytes < required_bytes) {
            continue;
        }

        uint64_t region_start = align_up_u64(region->base_address, PAGE_SIZE);
        uint64_t region_end = align_down_u64(safe_region_end(region), PAGE_SIZE);

        /* Never Place The Bitmap Inside Physical Frame 0 (0x0000..0x0FFF). */
        if (region_start < PAGE_SIZE) {
            region_start = PAGE_SIZE;
        }

        if (region_end <= region_start || (region_end - region_start) < required_bytes) {
            continue;
        }

        uint64_t candidate_end = region_start + required_bytes;
        if (!span_overlaps_non_usable_region(boot_info, region_start, candidate_end)) {
            return region_start;
        }
    }

    return 0ULL;
}

static const char *region_type_to_string(MemoryRegionType type) {
    switch (type) {
        case MEMORY_REGION_USABLE:
            return "Usable";
        case MEMORY_REGION_RESERVED:
            return "Reserved";
        case MEMORY_REGION_ACPI_RECLAIMABLE:
            return "ACPI Reclaimable";
        case MEMORY_REGION_ACPI_NVS:
            return "ACPI NVS";
        case MEMORY_REGION_BAD:
            return "Bad Memory";
        case MEMORY_REGION_BOOTLOADER_RECLAIMABLE:
            return "Bootloader Reclaimable";
        case MEMORY_REGION_KERNEL_AND_MODULES:
            return "Kernel And Modules";
        case MEMORY_REGION_FRAMEBUFFER:
            return "Framebuffer";
        default:
            return "Unknown";
    }
}

void pmm_initialize(const BootInformation *boot_info) {
    if (boot_info == NULL) {
        KERNEL_PANIC("Null BootInformation Pointer Passed To pmm_initialize");
    }
    if (!boot_info->has_hhdm) {
        KERNEL_PANIC("HHDM Offset Required For Physical Memory Manager");
    }
    if (!boot_info->has_memory_map || boot_info->memory_region_count == 0ULL) {
        KERNEL_PANIC("Bootloader Memory Map Missing Or Empty");
    }

    g_boot_info = boot_info;

    uint64_t highest_usable_end = 0ULL;
    for (uint64_t i = 0; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *region = &boot_info->memory_regions[i];
        if (region->region_type != MEMORY_REGION_USABLE || region->length_bytes == 0ULL) {
            continue;
        }
        uint64_t aligned_end = align_down_u64(safe_region_end(region), PAGE_SIZE);
        if (aligned_end > highest_usable_end) {
            highest_usable_end = aligned_end;
        }
    }

    if (highest_usable_end <= PAGE_SIZE) {
        KERNEL_PANIC("No Usable Physical Memory Above Frame Zero");
    }

    g_highest_managed_address = highest_usable_end;
    g_total_frames = highest_usable_end / PAGE_SIZE;

    uint64_t raw_bitmap_bytes = (g_total_frames + 7ULL) / 8ULL;
    g_bitmap_size_bytes = align_up_u64(raw_bitmap_bytes, PAGE_SIZE);
    g_bitmap_total_bytes = g_bitmap_size_bytes * 2ULL;

    g_bitmap_phys_base = find_bitmap_physical_base(boot_info, g_bitmap_total_bytes);
    if (g_bitmap_phys_base == 0ULL) {
        KERNEL_PANIC("Unable To Locate Usable Memory Region For Frame Bitmap");
    }

    g_bitmap = (uint8_t *)(uintptr_t)(boot_info->hhdm_offset + g_bitmap_phys_base);
    g_reserved_bitmap = g_bitmap + g_bitmap_size_bytes;

    /* Safe-By-Default: Mark All Frames And Padding Bits Reserved Before Unmarking Usable RAM. */
    memset(g_bitmap, 0xFF, (size_t)g_bitmap_size_bytes);

    /* Mark Interior Page-Aligned Spans Of Usable Regions As Free. */
    for (uint64_t i = 0; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *region = &boot_info->memory_regions[i];
        if (region->region_type != MEMORY_REGION_USABLE || region->length_bytes == 0ULL) {
            continue;
        }

        uint64_t start = align_up_u64(region->base_address, PAGE_SIZE);
        uint64_t end = align_down_u64(safe_region_end(region), PAGE_SIZE);
        if (end > g_highest_managed_address) {
            end = g_highest_managed_address;
        }

        for (uint64_t addr = start; addr < end; addr += PAGE_SIZE) {
            bitmap_clear_bit(addr / PAGE_SIZE);
        }
    }

    /* Permanently Reserve Physical Frame 0 (0x0000..0x0FFF). */
    bitmap_set_bit(0ULL);

    /* Re-Reserve All Non-Usable Regions (Kernel, Bootloader, Firmware, ACPI, Framebuffer). */
    for (uint64_t i = 0; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *region = &boot_info->memory_regions[i];
        if (region->region_type == MEMORY_REGION_USABLE || region->length_bytes == 0ULL) {
            continue;
        }

        uint64_t start = align_down_u64(region->base_address, PAGE_SIZE);
        if (start >= g_highest_managed_address) {
            continue;
        }

        uint64_t end = align_up_u64(safe_region_end(region), PAGE_SIZE);
        if (end > g_highest_managed_address) {
            end = g_highest_managed_address;
        }

        for (uint64_t addr = start; addr < end; addr += PAGE_SIZE) {
            bitmap_set_bit(addr / PAGE_SIZE);
        }
    }

    /* Reserve The Frame Bitmaps' Own Backing Physical Pages. */
    uint64_t bitmap_end = g_bitmap_phys_base + g_bitmap_total_bytes;
    for (uint64_t addr = g_bitmap_phys_base; addr < bitmap_end; addr += PAGE_SIZE) {
        bitmap_set_bit(addr / PAGE_SIZE);
    }

    /* Snapshot Permanent Reservation Mask For O(1) Validation In pmm_free_frame. */
    memcpy(g_reserved_bitmap, g_bitmap, (size_t)g_bitmap_size_bytes);

    g_free_frames = 0ULL;
    for (uint64_t frame = 0ULL; frame < g_total_frames; frame++) {
        if (!bitmap_test_bit(frame)) {
            g_free_frames++;
        }
    }

    g_allocated_frames = 0ULL;
    g_reserved_frames = g_total_frames - g_free_frames;
    g_next_search_frame = 1ULL;
    g_pmm_initialized = true;
}

static bool pmm_is_frame_permanently_reserved_locked(uint64_t physical_address) {
    if (!g_pmm_initialized || (physical_address & (PAGE_SIZE - 1ULL)) != 0ULL) {
        return true;
    }

    uint64_t frame_index = physical_address / PAGE_SIZE;
    if (frame_index == 0ULL || frame_index >= g_total_frames) {
        return true;
    }

    uint64_t byte_index = frame_index >> 3U;
    uint8_t bit_mask = (uint8_t)(1U << (frame_index & 7ULL));
    return (g_reserved_bitmap[byte_index] & bit_mask) != 0U;
}

bool pmm_is_frame_permanently_reserved(uint64_t physical_address) {
    return pmm_is_frame_permanently_reserved_locked(physical_address);
}

static uint64_t scan_free_frame_range(uint64_t start_frame, uint64_t end_frame) {
    uint64_t frame = start_frame;

    /* Align Up To A 64-Frame Word Boundary When Scanning Large Spans. */
    while (frame < end_frame && (frame & 63ULL) != 0ULL) {
        if (!bitmap_test_bit(frame)) {
            return frame;
        }
        frame++;
    }

    const uint64_t *words = (const uint64_t *)(const void *)g_bitmap;
    uint64_t end_word = end_frame >> 6U;
    for (uint64_t word_idx = frame >> 6U; word_idx < end_word; word_idx++) {
        if (words[word_idx] != UINT64_MAX) {
            uint64_t base_frame = word_idx << 6U;
            for (uint64_t bit = 0ULL; bit < 64ULL; bit++) {
                uint64_t candidate = base_frame + bit;
                if (candidate < end_frame && !bitmap_test_bit(candidate)) {
                    return candidate;
                }
            }
        }
    }

    frame = end_word << 6U;
    if (frame < start_frame) {
        frame = start_frame;
    }
    while (frame < end_frame) {
        if (!bitmap_test_bit(frame)) {
            return frame;
        }
        frame++;
    }

    return 0ULL;
}

uint64_t pmm_allocate_frame(void) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_pmm_lock);
    if (!g_pmm_initialized || g_free_frames == 0ULL) {
        spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
        return 0ULL;
    }

    uint64_t frame = scan_free_frame_range(g_next_search_frame, g_total_frames);
    if (frame == 0ULL && g_next_search_frame > 1ULL) {
        frame = scan_free_frame_range(1ULL, g_next_search_frame);
    }

    if (frame == 0ULL) {
        spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
        return 0ULL;
    }

    bitmap_set_bit(frame);
    g_free_frames--;
    g_allocated_frames++;
    g_next_search_frame = (frame + 1ULL < g_total_frames) ? (frame + 1ULL) : 1ULL;

    spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
    return frame * PAGE_SIZE;
}

bool pmm_free_frame(uint64_t physical_address) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_pmm_lock);
    if (!g_pmm_initialized || (physical_address & (PAGE_SIZE - 1ULL)) != 0ULL) {
        spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
        return false;
    }

    uint64_t frame = physical_address / PAGE_SIZE;
    if (frame == 0ULL || frame >= g_total_frames ||
        pmm_is_frame_permanently_reserved_locked(physical_address) ||
        !bitmap_test_bit(frame)) {
        spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
        return false;
    }

    bitmap_clear_bit(frame);
    g_free_frames++;
    if (g_allocated_frames > 0ULL) {
        g_allocated_frames--;
    }
    if (frame < g_next_search_frame) {
        g_next_search_frame = frame;
    }

    spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
    return true;
}

bool pmm_is_frame_allocated(uint64_t physical_address) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_pmm_lock);
    if (!g_pmm_initialized || (physical_address & (PAGE_SIZE - 1ULL)) != 0ULL) {
        spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
        return true;
    }
    uint64_t frame = physical_address / PAGE_SIZE;
    bool result = (frame >= g_total_frames) ? true : bitmap_test_bit(frame);
    spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
    return result;
}

void pmm_get_statistics(PhysicalMemoryStatistics *stats) {
    if (stats == NULL) {
        return;
    }
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_pmm_lock);
    stats->total_frames = g_total_frames;
    stats->free_frames = g_free_frames;
    stats->allocated_frames = g_allocated_frames;
    stats->reserved_frames = g_reserved_frames;
    stats->highest_managed_address = g_highest_managed_address;
    stats->bitmap_physical_address = g_bitmap_phys_base;
    stats->bitmap_size_bytes = g_bitmap_size_bytes;
    spinlock_release_irqrestore(&g_pmm_lock, saved_rflags);
}

void pmm_log_memory_map(const BootInformation *boot_info) {
    if (boot_info == NULL) {
        return;
    }

    serial_write_line("[DOS PMM] Physical Memory Map:");
    for (uint64_t i = 0; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *region = &boot_info->memory_regions[i];
        serial_write_string("  [");
        serial_write_dec_u64(i);
        serial_write_string("] ");
        serial_write_hex_u64(region->base_address);
        serial_write_string(" .. ");
        serial_write_hex_u64(safe_region_end(region));
        serial_write_string(" (");
        serial_write_dec_u64(region->length_bytes / 1024ULL);
        serial_write_string(" KiB) : ");
        serial_write_line(region_type_to_string(region->region_type));
    }
    if (boot_info->memory_regions_truncated) {
        serial_write_line("[DOS PMM] Warning: Bootloader Memory Map Truncated At 128 Entries");
    }
}

void pmm_log_statistics(void) {
    PhysicalMemoryStatistics stats;
    pmm_get_statistics(&stats);

    serial_write_string("[DOS PMM] Bitmap Address: ");
    serial_write_hex_u64(stats.bitmap_physical_address);
    serial_write_string(" (");
    serial_write_dec_u64(stats.bitmap_size_bytes);
    serial_write_line(" Bytes)");

    serial_write_string("[DOS PMM] Managed Ceiling: ");
    serial_write_hex_u64(stats.highest_managed_address);
    serial_write_line("");

    serial_write_string("[DOS PMM] Frames Total=");
    serial_write_dec_u64(stats.total_frames);
    serial_write_string(" Free=");
    serial_write_dec_u64(stats.free_frames);
    serial_write_string(" Reserved=");
    serial_write_dec_u64(stats.reserved_frames);
    serial_write_string(" Allocated=");
    serial_write_dec_u64(stats.allocated_frames);
    serial_write_line("");
}
