#include "PhysicalMemoryTest.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"

#include <stddef.h>

static uint64_t find_reserved_sample_address(const BootInformation *boot_info,
                                             const PhysicalMemoryStatistics *stats) {
    for (uint64_t i = 0; i < boot_info->memory_region_count; i++) {
        const PhysicalMemoryRegion *region = &boot_info->memory_regions[i];
        if (region->region_type == MEMORY_REGION_KERNEL_AND_MODULES && region->length_bytes >= PAGE_SIZE) {
            return region->base_address & ~(PAGE_SIZE - 1ULL);
        }
    }
    return stats->bitmap_physical_address;
}

void pmm_run_self_tests(const BootInformation *boot_info) {
    PhysicalMemoryStatistics initial_stats;
    pmm_get_statistics(&initial_stats);

    if (initial_stats.free_frames < 4ULL || initial_stats.allocated_frames != 0ULL) {
        KERNEL_PANIC("PMM Initial State Invalid Before Self-Tests");
    }

    /* Test 1: Basic Allocation, Alignment, Distinctness, And Tracking. */
    uint64_t frame_a = pmm_allocate_frame();
    uint64_t frame_b = pmm_allocate_frame();
    if (frame_a == 0ULL || frame_b == 0ULL || frame_a == frame_b) {
        KERNEL_PANIC("PMM Basic Allocation Failed");
    }
    if ((frame_a & (PAGE_SIZE - 1ULL)) != 0ULL || (frame_b & (PAGE_SIZE - 1ULL)) != 0ULL) {
        KERNEL_PANIC("PMM Returned Unaligned Physical Frame");
    }
    if (!pmm_is_frame_allocated(frame_a) || !pmm_is_frame_allocated(frame_b)) {
        KERNEL_PANIC("PMM Did Not Mark Allocated Frames");
    }
    if (pmm_is_frame_permanently_reserved(frame_a) || pmm_is_frame_permanently_reserved(frame_b)) {
        KERNEL_PANIC("PMM Returned A Reserved Frame");
    }

    PhysicalMemoryStatistics mid_stats;
    pmm_get_statistics(&mid_stats);
    if (mid_stats.allocated_frames != 2ULL ||
        mid_stats.free_frames != initial_stats.free_frames - 2ULL) {
        KERNEL_PANIC("PMM Statistics Mismatch After Two Allocations");
    }

    /* Test 2: Release And Boundary Rejection (Null, Unaligned, Out-Of-Range, Reserved, Double-Free). */
    if (!pmm_free_frame(frame_a) || !pmm_free_frame(frame_b)) {
        KERNEL_PANIC("PMM Failed To Free Valid Frames");
    }
    if (pmm_free_frame(frame_a)) {
        KERNEL_PANIC("PMM Allowed Double-Free Of Frame");
    }
    if (pmm_free_frame(0ULL)) {
        KERNEL_PANIC("PMM Allowed Freeing Physical Frame Zero");
    }
    if (pmm_free_frame(frame_a + 123ULL)) {
        KERNEL_PANIC("PMM Allowed Freeing Unaligned Physical Address");
    }
    if (pmm_free_frame(0xFFFFFFFFFFFFF000ULL)) {
        KERNEL_PANIC("PMM Allowed Freeing Out-Of-Range Physical Address");
    }
    if (pmm_free_frame(initial_stats.bitmap_physical_address)) {
        KERNEL_PANIC("PMM Allowed Freeing Frame Bitmap Storage");
    }

    uint64_t reserved_addr = find_reserved_sample_address(boot_info, &initial_stats);
    if (pmm_free_frame(reserved_addr)) {
        KERNEL_PANIC("PMM Allowed Freeing Kernel Or Reserved Region");
    }

    /* Test 3: Full Exhaustion, OOM Sentinel, Reserved Exclusion, And Complete Release. */
    uint64_t allocated_count = 0ULL;
    for (;;) {
        uint64_t addr = pmm_allocate_frame();
        if (addr == 0ULL) {
            break;
        }
        if (pmm_is_frame_permanently_reserved(addr)) {
            KERNEL_PANIC("PMM Exhaustion Returned A Permanently Reserved Frame");
        }
        allocated_count++;
    }

    if (allocated_count != initial_stats.free_frames) {
        KERNEL_PANIC("PMM Exhaustion Count Did Not Match Initial Free Frames");
    }
    if (pmm_allocate_frame() != 0ULL) {
        KERNEL_PANIC("PMM Did Not Return Zero After Exhaustion");
    }

    for (uint64_t frame = 1ULL; frame < initial_stats.total_frames; frame++) {
        uint64_t addr = frame * PAGE_SIZE;
        if (!pmm_is_frame_permanently_reserved(addr)) {
            if (!pmm_free_frame(addr)) {
                KERNEL_PANIC("PMM Failed To Release Allocated Frame During Cleanup");
            }
        }
    }

    PhysicalMemoryStatistics final_stats;
    pmm_get_statistics(&final_stats);
    if (final_stats.free_frames != initial_stats.free_frames ||
        final_stats.allocated_frames != 0ULL) {
        KERNEL_PANIC("PMM Failed To Restore Exact Initial Free Count After Release");
    }

    serial_write_string("[DOS PMM TEST] PASS: Verified ");
    serial_write_dec_u64(allocated_count);
    serial_write_line(" Allocatable Frames, Boundary Rejections, And Full Release");
}
