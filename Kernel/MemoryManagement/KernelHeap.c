#include "KernelHeap.h"
#include "FreestandingRuntime.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "Spinlock.h"
#include "VirtualMemoryManager.h"

#include <stddef.h>

#define KERNEL_HEAP_VIRTUAL_BASE  0xFFFFC00000000000ULL
#define KERNEL_HEAP_INITIAL_PAGES 16U
#define KERNEL_HEAP_MAX_BYTES     (16ULL * 1024ULL * 1024ULL)
#define HEAP_BLOCK_MAGIC          0x444F534850424C4BULL

typedef struct __attribute__((aligned(16))) HeapBlockHeader {
    uint64_t magic;
    uint64_t payload_size;
    struct HeapBlockHeader *prev;
    struct HeapBlockHeader *next;
    uint8_t is_free;
    uint8_t reserved[7];
} HeapBlockHeader;

_Static_assert(sizeof(HeapBlockHeader) == 48U, "HeapBlockHeader Must Be 48 Bytes");
_Static_assert((sizeof(HeapBlockHeader) % HEAP_ALIGNMENT) == 0U,
               "HeapBlockHeader Must Preserve 16-Byte Payload Alignment");

static uint64_t g_heap_start = 0ULL;
static uint64_t g_heap_end = 0ULL;
static HeapBlockHeader *g_heap_head = NULL;
static HeapBlockHeader *g_heap_tail = NULL;
static uint64_t g_oom_failures = 0ULL;
static bool g_heap_initialized = false;
static Spinlock g_heap_lock = SPINLOCK_INIT;

static uint64_t align_up_u64(uint64_t value, uint64_t alignment) {
    uint64_t mask = alignment - 1ULL;
    if (value > UINT64_MAX - mask) {
        return UINT64_MAX & ~mask;
    }
    return (value + mask) & ~mask;
}

static bool map_heap_pages(uint64_t virtual_base, uint64_t page_count) {
    AddressSpace *kernel_space = (AddressSpace *)(uintptr_t)vmm_get_kernel_address_space();

    for (uint64_t i = 0ULL; i < page_count; i++) {
        uint64_t vaddr = virtual_base + (i * PAGE_SIZE);
        uint64_t phys = pmm_allocate_frame();
        if (phys == 0ULL) {
            for (uint64_t rollback = 0ULL; rollback < i; rollback++) {
                uint64_t unmapped_phys = 0ULL;
                if (vmm_unmap_page(kernel_space, virtual_base + (rollback * PAGE_SIZE), &unmapped_phys)) {
                    (void)pmm_free_frame(unmapped_phys);
                }
            }
            return false;
        }

        if (!vmm_map_page(kernel_space, vaddr, phys, VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE)) {
            (void)pmm_free_frame(phys);
            for (uint64_t rollback = 0ULL; rollback < i; rollback++) {
                uint64_t unmapped_phys = 0ULL;
                if (vmm_unmap_page(kernel_space, virtual_base + (rollback * PAGE_SIZE), &unmapped_phys)) {
                    (void)pmm_free_frame(unmapped_phys);
                }
            }
            return false;
        }
    }

    return true;
}

static void split_block_if_large(HeapBlockHeader *block, uint64_t required_payload) {
    uint64_t min_split_bytes = sizeof(HeapBlockHeader) + HEAP_ALIGNMENT;
    if (block->payload_size < required_payload + min_split_bytes) {
        return;
    }

    uint8_t *block_bytes = (uint8_t *)block;
    HeapBlockHeader *remainder =
        (HeapBlockHeader *)(block_bytes + sizeof(HeapBlockHeader) + required_payload);

    remainder->magic = HEAP_BLOCK_MAGIC;
    remainder->payload_size = block->payload_size - required_payload - sizeof(HeapBlockHeader);
    remainder->prev = block;
    remainder->next = block->next;
    remainder->is_free = 1U;
    memzero(remainder->reserved, sizeof(remainder->reserved));

    if (block->next != NULL) {
        block->next->prev = remainder;
    } else {
        g_heap_tail = remainder;
    }

    block->next = remainder;
    block->payload_size = required_payload;
}

static bool heap_expand_for_request(uint64_t required_payload) {
    uint64_t current_size = g_heap_end - g_heap_start;
    bool extend_tail = (g_heap_tail != NULL) && (g_heap_tail->is_free != 0U);

    uint64_t needed_bytes = 0ULL;
    if (extend_tail) {
        if (required_payload <= g_heap_tail->payload_size) {
            return true;
        }
        needed_bytes = required_payload - g_heap_tail->payload_size;
    } else {
        if (required_payload > KERNEL_HEAP_MAX_BYTES - sizeof(HeapBlockHeader)) {
            return false;
        }
        needed_bytes = sizeof(HeapBlockHeader) + required_payload;
    }

    uint64_t expand_bytes = align_up_u64(needed_bytes, PAGE_SIZE);
    if (expand_bytes == 0ULL || expand_bytes > (KERNEL_HEAP_MAX_BYTES - current_size)) {
        return false;
    }

    uint64_t page_count = expand_bytes / PAGE_SIZE;
    if (!map_heap_pages(g_heap_end, page_count)) {
        return false;
    }

    if (extend_tail) {
        g_heap_tail->payload_size += expand_bytes;
    } else {
        HeapBlockHeader *new_tail = (HeapBlockHeader *)(uintptr_t)g_heap_end;
        new_tail->magic = HEAP_BLOCK_MAGIC;
        new_tail->payload_size = expand_bytes - sizeof(HeapBlockHeader);
        new_tail->prev = g_heap_tail;
        new_tail->next = NULL;
        new_tail->is_free = 1U;
        memzero(new_tail->reserved, sizeof(new_tail->reserved));

        if (g_heap_tail != NULL) {
            g_heap_tail->next = new_tail;
        } else {
            g_heap_head = new_tail;
        }
        g_heap_tail = new_tail;
    }

    g_heap_end += expand_bytes;
    return true;
}

static HeapBlockHeader *validate_allocated_pointer(void *ptr) {
    if (!g_heap_initialized || ptr == NULL) {
        return NULL;
    }

    uint64_t addr = (uint64_t)(uintptr_t)ptr;
    if (addr < g_heap_start + sizeof(HeapBlockHeader) || addr >= g_heap_end) {
        return NULL;
    }
    if ((addr & (HEAP_ALIGNMENT - 1ULL)) != 0ULL) {
        return NULL;
    }

    HeapBlockHeader *block = (HeapBlockHeader *)(uintptr_t)(addr - sizeof(HeapBlockHeader));
    if (block->magic != HEAP_BLOCK_MAGIC || block->is_free != 0U) {
        return NULL;
    }
    if (block->payload_size > (g_heap_end - addr)) {
        return NULL;
    }
    if (block->prev == NULL) {
        if (block != g_heap_head) {
            return NULL;
        }
    } else {
        uint64_t prev_addr = (uint64_t)(uintptr_t)block->prev;
        if (prev_addr < g_heap_start || prev_addr >= (uint64_t)(uintptr_t)block || block->prev->next != block) {
            return NULL;
        }
    }
    if (block->next == NULL) {
        if (block != g_heap_tail) {
            return NULL;
        }
    } else {
        uint64_t next_addr = (uint64_t)(uintptr_t)block->next;
        if (next_addr <= addr || next_addr >= g_heap_end || block->next->prev != block) {
            return NULL;
        }
    }

    return block;
}

static HeapBlockHeader *coalesce_block(HeapBlockHeader *block) {
    if (block->next != NULL && block->next->is_free != 0U) {
        HeapBlockHeader *next_block = block->next;
        block->payload_size += sizeof(HeapBlockHeader) + next_block->payload_size;
        block->next = next_block->next;
        if (next_block->next != NULL) {
            next_block->next->prev = block;
        } else {
            g_heap_tail = block;
        }
        next_block->magic = 0ULL;
    }

    if (block->prev != NULL && block->prev->is_free != 0U) {
        HeapBlockHeader *prev_block = block->prev;
        prev_block->payload_size += sizeof(HeapBlockHeader) + block->payload_size;
        prev_block->next = block->next;
        if (block->next != NULL) {
            block->next->prev = prev_block;
        } else {
            g_heap_tail = prev_block;
        }
        block->magic = 0ULL;
        block = prev_block;
    }

    return block;
}

void heap_initialize(void) {
    uint64_t initial_bytes = (uint64_t)KERNEL_HEAP_INITIAL_PAGES * PAGE_SIZE;

    if (!map_heap_pages(KERNEL_HEAP_VIRTUAL_BASE, KERNEL_HEAP_INITIAL_PAGES)) {
        KERNEL_PANIC("Failed To Map Initial Kernel Heap Pages");
    }

    g_heap_start = KERNEL_HEAP_VIRTUAL_BASE;
    g_heap_end = KERNEL_HEAP_VIRTUAL_BASE + initial_bytes;
    g_oom_failures = 0ULL;

    g_heap_head = (HeapBlockHeader *)(uintptr_t)g_heap_start;
    g_heap_head->magic = HEAP_BLOCK_MAGIC;
    g_heap_head->payload_size = initial_bytes - sizeof(HeapBlockHeader);
    g_heap_head->prev = NULL;
    g_heap_head->next = NULL;
    g_heap_head->is_free = 1U;
    memzero(g_heap_head->reserved, sizeof(g_heap_head->reserved));
    g_heap_tail = g_heap_head;
    g_heap_initialized = true;

    serial_write_string("[DOS HEAP] Initialized At ");
    serial_write_hex_u64(g_heap_start);
    serial_write_string(" (Initial=");
    serial_write_dec_u64(initial_bytes / 1024ULL);
    serial_write_string(" KiB, Max=");
    serial_write_dec_u64(KERNEL_HEAP_MAX_BYTES / (1024ULL * 1024ULL));
    serial_write_line(" MiB)");
}

static void *kmalloc_locked(size_t size) {
    if (!g_heap_initialized || size == 0U) {
        return NULL;
    }

    if ((uint64_t)size > KERNEL_HEAP_MAX_BYTES - sizeof(HeapBlockHeader)) {
        g_oom_failures++;
        serial_write_string("[DOS HEAP] Out Of Memory: Requested Size Exceeds Heap Limit (");
        serial_write_dec_u64((uint64_t)size);
        serial_write_line(" Bytes)");
        return NULL;
    }

    uint64_t aligned_size = align_up_u64((uint64_t)size, HEAP_ALIGNMENT);
    HeapBlockHeader *cursor = g_heap_head;
    while (cursor != NULL) {
        if (cursor->magic != HEAP_BLOCK_MAGIC) {
            return NULL;
        }
        if (cursor->is_free != 0U && cursor->payload_size >= aligned_size) {
            split_block_if_large(cursor, aligned_size);
            cursor->is_free = 0U;
            return (void *)((uint8_t *)cursor + sizeof(HeapBlockHeader));
        }
        cursor = cursor->next;
    }

    if (!heap_expand_for_request(aligned_size)) {
        g_oom_failures++;
        serial_write_string("[DOS HEAP] Out Of Memory: Unable To Expand Heap For ");
        serial_write_dec_u64(aligned_size);
        serial_write_line(" Bytes");
        return NULL;
    }

    HeapBlockHeader *target = g_heap_tail;
    if (target != NULL && target->is_free != 0U && target->payload_size >= aligned_size) {
        split_block_if_large(target, aligned_size);
        target->is_free = 0U;
        return (void *)((uint8_t *)target + sizeof(HeapBlockHeader));
    }

    return NULL;
}

static bool heap_try_free_locked(void *ptr) {
    HeapBlockHeader *block = validate_allocated_pointer(ptr);
    if (block == NULL) {
        return false;
    }

    block->is_free = 1U;
    (void)coalesce_block(block);
    return true;
}

void *kmalloc(size_t size) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_heap_lock);
    void *ptr = kmalloc_locked(size);
    spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
    return ptr;
}

void *kcalloc(size_t element_count, size_t element_size) {
    if (element_count == 0U || element_size == 0U) {
        return NULL;
    }
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_heap_lock);
    if (element_count > (SIZE_MAX / element_size)) {
        g_oom_failures++;
        spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
        serial_write_line("[DOS HEAP] Out Of Memory: Multiplication Overflow In kcalloc");
        return NULL;
    }

    size_t total_bytes = element_count * element_size;
    void *ptr = kmalloc_locked(total_bytes);
    if (ptr != NULL) {
        memzero(ptr, total_bytes);
    }
    spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
    return ptr;
}

void *krealloc(void *ptr, size_t new_size) {
    if (ptr == NULL) {
        return kmalloc(new_size);
    }
    if (new_size == 0U) {
        kfree(ptr);
        return NULL;
    }

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_heap_lock);
    HeapBlockHeader *block = validate_allocated_pointer(ptr);
    if (block == NULL) {
        spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
        KERNEL_PANIC("Invalid Pointer Passed To krealloc");
    }

    if ((uint64_t)new_size > KERNEL_HEAP_MAX_BYTES - sizeof(HeapBlockHeader)) {
        g_oom_failures++;
        spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
        return NULL;
    }

    uint64_t aligned_new_size = align_up_u64((uint64_t)new_size, HEAP_ALIGNMENT);
    if (block->payload_size >= aligned_new_size) {
        split_block_if_large(block, aligned_new_size);
        if (block->next != NULL && block->next->is_free != 0U) {
            (void)coalesce_block(block->next);
        }
        spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
        return ptr;
    }

    if (block->next != NULL && block->next->is_free != 0U) {
        uint64_t combined_size = block->payload_size + sizeof(HeapBlockHeader) + block->next->payload_size;
        if (combined_size >= aligned_new_size) {
            HeapBlockHeader *next_block = block->next;
            block->payload_size = combined_size;
            block->next = next_block->next;
            if (next_block->next != NULL) {
                next_block->next->prev = block;
            } else {
                g_heap_tail = block;
            }
            next_block->magic = 0ULL;
            split_block_if_large(block, aligned_new_size);
            spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
            return ptr;
        }
    }

    void *new_ptr = kmalloc_locked(new_size);
    if (new_ptr == NULL) {
        spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
        return NULL;
    }

    size_t copy_bytes = (block->payload_size < (uint64_t)new_size)
        ? (size_t)block->payload_size
        : new_size;
    memcpy(new_ptr, ptr, copy_bytes);
    (void)heap_try_free_locked(ptr);
    spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
    return new_ptr;
}

bool heap_try_free(void *ptr) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_heap_lock);
    bool freed = heap_try_free_locked(ptr);
    spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
    return freed;
}

void kfree(void *ptr) {
    if (ptr == NULL) {
        return;
    }
    if (!heap_try_free(ptr)) {
        KERNEL_PANIC("Invalid Or Double Free Detected In Kernel Heap");
    }
}

bool heap_verify_integrity(void) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_heap_lock);
    if (!g_heap_initialized || g_heap_head == NULL) {
        spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
        return false;
    }

    HeapBlockHeader *cursor = g_heap_head;
    HeapBlockHeader *expected_prev = NULL;
    uint64_t accounted_bytes = 0ULL;

    while (cursor != NULL) {
        uint64_t cursor_addr = (uint64_t)(uintptr_t)cursor;
        if (cursor_addr < g_heap_start || cursor_addr >= g_heap_end) {
            spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
            return false;
        }
        if (cursor->magic != HEAP_BLOCK_MAGIC || cursor->prev != expected_prev) {
            spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
            return false;
        }

        uint64_t block_total = sizeof(HeapBlockHeader) + cursor->payload_size;
        if (cursor->next != NULL) {
            uint64_t expected_next = cursor_addr + block_total;
            if ((uint64_t)(uintptr_t)cursor->next != expected_next) {
                spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
                return false;
            }
        } else if (cursor != g_heap_tail) {
            spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
            return false;
        }

        accounted_bytes += block_total;
        expected_prev = cursor;
        cursor = cursor->next;
    }

    bool valid = (accounted_bytes == (g_heap_end - g_heap_start));
    spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
    return valid;
}

void heap_get_statistics(HeapStatistics *stats) {
    if (stats == NULL) {
        return;
    }

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_heap_lock);
    memzero(stats, sizeof(*stats));
    stats->heap_start_virtual = g_heap_start;
    stats->heap_end_virtual = g_heap_end;
    stats->total_mapped_bytes = g_heap_end - g_heap_start;
    stats->oom_failure_count = g_oom_failures;

    const HeapBlockHeader *cursor = g_heap_head;
    while (cursor != NULL) {
        stats->total_block_count++;
        if (cursor->is_free != 0U) {
            stats->free_block_count++;
            stats->free_payload_bytes += cursor->payload_size;
        } else {
            stats->allocated_block_count++;
            stats->used_payload_bytes += cursor->payload_size;
        }
        cursor = cursor->next;
    }
    spinlock_release_irqrestore(&g_heap_lock, saved_rflags);
}

void heap_log_statistics(void) {
    HeapStatistics stats;
    heap_get_statistics(&stats);

    serial_write_string("[DOS HEAP] Mapped=");
    serial_write_dec_u64(stats.total_mapped_bytes / 1024ULL);
    serial_write_string(" KiB UsedPayload=");
    serial_write_dec_u64(stats.used_payload_bytes);
    serial_write_string(" B FreePayload=");
    serial_write_dec_u64(stats.free_payload_bytes);
    serial_write_string(" B Blocks=");
    serial_write_dec_u64(stats.total_block_count);
    serial_write_string(" (Alloc=");
    serial_write_dec_u64(stats.allocated_block_count);
    serial_write_string(", Free=");
    serial_write_dec_u64(stats.free_block_count);
    serial_write_string(", OOM=");
    serial_write_dec_u64(stats.oom_failure_count);
    serial_write_line(")");
}
