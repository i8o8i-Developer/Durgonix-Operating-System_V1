#ifndef DOS_KERNEL_HEAP_H
#define DOS_KERNEL_HEAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HEAP_ALIGNMENT 16U

typedef struct HeapStatistics {
    uint64_t heap_start_virtual;
    uint64_t heap_end_virtual;
    uint64_t total_mapped_bytes;
    uint64_t used_payload_bytes;
    uint64_t free_payload_bytes;
    uint64_t total_block_count;
    uint64_t free_block_count;
    uint64_t allocated_block_count;
    uint64_t oom_failure_count;
} HeapStatistics;

void heap_initialize(void);
void *kmalloc(size_t size);
void *kcalloc(size_t element_count, size_t element_size);
void *krealloc(void *ptr, size_t new_size);
void kfree(void *ptr);
bool heap_try_free(void *ptr);
bool heap_verify_integrity(void);
void heap_get_statistics(HeapStatistics *stats);
void heap_log_statistics(void);

#endif
