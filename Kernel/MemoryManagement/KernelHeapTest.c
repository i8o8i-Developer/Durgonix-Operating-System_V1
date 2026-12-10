#include "KernelHeapTest.h"
#include "FreestandingRuntime.h"
#include "KernelHeap.h"
#include "Panic.h"
#include "Serial.h"

#include <stddef.h>
#include <stdint.h>

#define HEAP_TEST_ALLOC_COUNT 24U

static void test_freestanding_utilities(void) {
    char buffer[16];
    memzero(buffer, sizeof(buffer));

    if (!cstr_copy_bounded(buffer, "DOSV1", sizeof(buffer))) {
        KERNEL_PANIC("cstr_copy_bounded Reported False Truncation");
    }
    if (cstr_length(buffer) != 5U || cstr_bounded_length(buffer, 3U) != 3U) {
        KERNEL_PANIC("Freestanding String Length Check Failed");
    }
    if (cstr_compare(buffer, "DOSV1") != 0 ||
        cstr_compare("ABC", "ABD") >= 0 ||
        cstr_compare_n("DOSV1_A", "DOSV1_B", 5U) != 0) {
        KERNEL_PANIC("Freestanding String Compare Check Failed");
    }

    char small_buf[4];
    if (cstr_copy_bounded(small_buf, "TRUNCATE", sizeof(small_buf))) {
        KERNEL_PANIC("cstr_copy_bounded Did Not Report Truncation");
    }
    if (small_buf[3] != '\0' || cstr_compare(small_buf, "TRU") != 0) {
        KERNEL_PANIC("cstr_copy_bounded Failed Null-Termination On Truncation");
    }
}

void heap_run_self_tests(void) {
    test_freestanding_utilities();

    if (!heap_verify_integrity()) {
        KERNEL_PANIC("Kernel Heap Failed Initial Integrity Verification");
    }

    /* Test 1: Zero-Size And Overflow Rejection. */
    if (kmalloc(0U) != NULL || kcalloc(0U, 32U) != NULL || kcalloc(32U, 0U) != NULL) {
        KERNEL_PANIC("Kernel Heap Returned Non-Null For Zero-Size Allocation");
    }
    if (kcalloc(SIZE_MAX, 2U) != NULL) {
        KERNEL_PANIC("kcalloc Failed To Reject Multiplication Overflow");
    }

    /* Test 2: Alignment, Non-Overlap, And Data Isolation Across Odd Sizes. */
    static const size_t ODD_SIZES[8] = { 1U, 7U, 15U, 17U, 33U, 129U, 513U, 4097U };
    uint8_t *ptrs[8];

    for (size_t i = 0U; i < 8U; i++) {
        ptrs[i] = (uint8_t *)kmalloc(ODD_SIZES[i]);
        if (ptrs[i] == NULL) {
            KERNEL_PANIC("Kernel Heap Failed Odd-Size Allocation");
        }
        if (((uintptr_t)ptrs[i] & (HEAP_ALIGNMENT - 1ULL)) != 0ULL) {
            KERNEL_PANIC("Kernel Heap Returned Unaligned Pointer");
        }
        memset(ptrs[i], (int)(0xA0U + i), ODD_SIZES[i]);
    }

    for (size_t i = 0U; i < 8U; i++) {
        for (size_t j = i + 1U; j < 8U; j++) {
            uint64_t a_start = (uint64_t)(uintptr_t)ptrs[i];
            uint64_t a_end = a_start + ODD_SIZES[i];
            uint64_t b_start = (uint64_t)(uintptr_t)ptrs[j];
            uint64_t b_end = b_start + ODD_SIZES[j];
            if (a_start < b_end && b_start < a_end) {
                KERNEL_PANIC("Kernel Heap Returned Overlapping Allocations");
            }
        }
        for (size_t k = 0U; k < ODD_SIZES[i]; k++) {
            if (ptrs[i][k] != (uint8_t)(0xA0U + i)) {
                KERNEL_PANIC("Kernel Heap Payload Pattern Corrupted");
            }
        }
    }

    for (size_t i = 0U; i < 8U; i++) {
        kfree(ptrs[i]);
    }

    HeapStatistics coalesced_stats;
    heap_get_statistics(&coalesced_stats);
    if (coalesced_stats.total_block_count != 1U || coalesced_stats.allocated_block_count != 0U) {
        KERNEL_PANIC("Kernel Heap Failed To Coalesce Freed Adjacent Blocks");
    }

    /* Test 3: Invalid Free Detection (Null, Stack Pointer, Misaligned, Double-Free). */
    uint64_t stack_dummy = 0x1234ULL;
    void *sample = kmalloc(64U);
    if (sample == NULL) {
        KERNEL_PANIC("Kernel Heap Failed 64-Byte Allocation");
    }

    if (heap_try_free(NULL) ||
        heap_try_free(&stack_dummy) ||
        heap_try_free((uint8_t *)sample + 8U)) {
        KERNEL_PANIC("Kernel Heap Accepted Invalid Free Pointer");
    }
    if (!heap_try_free(sample)) {
        KERNEL_PANIC("Kernel Heap Rejected Valid Free Pointer");
    }
    if (heap_try_free(sample)) {
        KERNEL_PANIC("Kernel Heap Allowed Double-Free");
    }

    /* Test 4: kcalloc Zero-Fill And krealloc Grow/Shrink Data Preservation. */
    uint8_t *zeroed = (uint8_t *)kcalloc(16U, sizeof(uint64_t));
    if (zeroed == NULL) {
        KERNEL_PANIC("kcalloc Failed");
    }
    for (size_t i = 0U; i < 128U; i++) {
        if (zeroed[i] != 0U) {
            KERNEL_PANIC("kcalloc Did Not Zero-Initialize Memory");
        }
    }
    zeroed[0] = 0x5AU;
    zeroed[127] = 0xA5U;

    uint8_t *grown = (uint8_t *)krealloc(zeroed, 512U);
    if (grown == NULL || grown[0] != 0x5AU || grown[127] != 0xA5U) {
        KERNEL_PANIC("krealloc Failed To Grow Or Preserve Data");
    }
    uint8_t *shrunk = (uint8_t *)krealloc(grown, 64U);
    if (shrunk == NULL || shrunk[0] != 0x5AU) {
        KERNEL_PANIC("krealloc Failed To Shrink Or Preserve Data");
    }
    kfree(shrunk);

    /* Test 5: Repeated Allocations Exceeding Initial 64 KiB (Dynamic Heap Expansion). */
    void *batch[HEAP_TEST_ALLOC_COUNT];
    for (size_t i = 0U; i < HEAP_TEST_ALLOC_COUNT; i++) {
        batch[i] = kmalloc(4096U);
        if (batch[i] == NULL) {
            KERNEL_PANIC("Kernel Heap Expansion Failed During Repeated 4 KiB Allocations");
        }
        memset(batch[i], (int)(0x30U + i), 4096U);
    }
    if (!heap_verify_integrity()) {
        KERNEL_PANIC("Kernel Heap Failed Integrity Check After Expansion");
    }
    for (size_t i = 0U; i < HEAP_TEST_ALLOC_COUNT; i++) {
        kfree(batch[i]);
    }

    /* Test 6: Defined Out-Of-Memory Behavior. */
    if (kmalloc(32ULL * 1024ULL * 1024ULL) != NULL) {
        KERNEL_PANIC("Kernel Heap Did Not Enforce Maximum Heap OOM Limit");
    }

    HeapStatistics final_stats;
    heap_get_statistics(&final_stats);
    if (!heap_verify_integrity() ||
        final_stats.total_block_count != 1U ||
        final_stats.allocated_block_count != 0U ||
        final_stats.oom_failure_count < 2ULL) {
        KERNEL_PANIC("Kernel Heap Final State Or OOM Counter Invalid");
    }

    serial_write_line("[DOS HEAP TEST] PASS: Verified Alignment, Coalescing, Expansion, Invalid Free, And OOM");
}
