#ifndef DOS_KERNEL_PHYSICAL_MEMORY_MANAGER_H
#define DOS_KERNEL_PHYSICAL_MEMORY_MANAGER_H

#include "BootInfo.h"

#include <stdbool.h>
#include <stdint.h>

#define PAGE_SIZE  4096ULL
#define PAGE_SHIFT 12U

typedef struct PhysicalMemoryStatistics {
    uint64_t total_frames;
    uint64_t free_frames;
    uint64_t allocated_frames;
    uint64_t reserved_frames;
    uint64_t highest_managed_address;
    uint64_t bitmap_physical_address;
    uint64_t bitmap_size_bytes;
} PhysicalMemoryStatistics;

void pmm_initialize(const BootInformation *boot_info);
uint64_t pmm_allocate_frame(void);
bool pmm_free_frame(uint64_t physical_address);
bool pmm_is_frame_allocated(uint64_t physical_address);
bool pmm_is_frame_permanently_reserved(uint64_t physical_address);
void pmm_get_statistics(PhysicalMemoryStatistics *stats);
void pmm_log_memory_map(const BootInformation *boot_info);
void pmm_log_statistics(void);

#endif
