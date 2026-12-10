#include "SchedulerTest.h"
#include "CpuControl.h"
#include "KernelHeap.h"
#include "Panic.h"
#include "Scheduler.h"
#include "Serial.h"
#include "Spinlock.h"
#include "Timer.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct WorkerContext {
    uint64_t seed;
    uint64_t iterations;
    volatile uint64_t checksum;
    volatile bool completed;
    bool use_yield;
} WorkerContext;

static Spinlock g_test_log_lock = SPINLOCK_INIT;

static bool verify_callee_saved_across_yield(uint64_t tag) {
    uint64_t out_rbx = 0ULL;
    uint64_t out_r12 = 0ULL;
    uint64_t out_r13 = 0ULL;
    uint64_t out_r14 = 0ULL;
    uint64_t out_r15 = 0ULL;

    uint64_t exp_rbx = 0x1111000000000000ULL ^ tag;
    uint64_t exp_r12 = 0x2222000000000000ULL ^ tag;
    uint64_t exp_r13 = 0x3333000000000000ULL ^ tag;
    uint64_t exp_r14 = 0x4444000000000000ULL ^ tag;
    uint64_t exp_r15 = 0x5555000000000000ULL ^ tag;

    __asm__ volatile(
        "mov %5, %%rbx\n\t"
        "mov %6, %%r12\n\t"
        "mov %7, %%r13\n\t"
        "mov %8, %%r14\n\t"
        "mov %9, %%r15\n\t"
        "call scheduler_yield\n\t"
        "mov %%rbx, %0\n\t"
        "mov %%r12, %1\n\t"
        "mov %%r13, %2\n\t"
        "mov %%r14, %3\n\t"
        "mov %%r15, %4\n\t"
        : "=m"(out_rbx), "=m"(out_r12), "=m"(out_r13), "=m"(out_r14), "=m"(out_r15)
        : "m"(exp_rbx), "m"(exp_r12), "m"(exp_r13), "m"(exp_r14), "m"(exp_r15)
        : "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "rbx", "r12", "r13", "r14", "r15", "memory", "cc"
    );

    return (out_rbx == exp_rbx) &&
           (out_r12 == exp_r12) &&
           (out_r13 == exp_r13) &&
           (out_r14 == exp_r14) &&
           (out_r15 == exp_r15);
}

static void worker_thread_entry(void *argument) {
    WorkerContext *ctx = (WorkerContext *)argument;
    if (ctx == NULL) {
        KERNEL_PANIC("Null WorkerContext Passed To Worker Thread");
    }

    const KernelThread *self = scheduler_get_current_thread();
    uint64_t acc = ctx->seed;

    for (uint64_t step = 0ULL; step < ctx->iterations; step++) {
        if (!verify_callee_saved_across_yield(ctx->seed + step)) {
            KERNEL_PANIC("Callee-Saved Register Corruption Across Context Switch");
        }
        acc = (acc * 131ULL) + step + 1ULL;
        if (ctx->use_yield) {
            scheduler_yield();
        } else {
            timer_sleep_ticks(1ULL);
        }
    }

    ctx->checksum = acc;
    ctx->completed = true;

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_test_log_lock);
    serial_write_string("[DOS SCHED] Thread Finished: ");
    serial_write_string((self != NULL) ? self->name : "Unknown");
    serial_write_string(" (TID=");
    serial_write_dec_u64((self != NULL) ? self->thread_id : 0ULL);
    serial_write_string(", Switches=");
    serial_write_dec_u64((self != NULL) ? self->switch_count : 0ULL);
    serial_write_string(", Checksum=");
    serial_write_hex_u64(acc);
    serial_write_line(")");
    spinlock_release_irqrestore(&g_test_log_lock, saved_rflags);
}

void scheduler_run_self_tests(void) {
    if (thread_create("InvalidNull", NULL, NULL) != NULL) {
        KERNEL_PANIC("Scheduler Accepted Null Entry Point");
    }

    HeapStatistics heap_before;
    heap_get_statistics(&heap_before);

    WorkerContext alpha = { .seed = 0x10U, .iterations = 4U, .checksum = 0U, .completed = false, .use_yield = true };
    WorkerContext beta = { .seed = 0x20U, .iterations = 4U, .checksum = 0U, .completed = false, .use_yield = false };
    WorkerContext gamma = { .seed = 0x30U, .iterations = 3U, .checksum = 0U, .completed = false, .use_yield = false };

    KernelThread *t_alpha = thread_create("WorkerAlpha", worker_thread_entry, &alpha);
    KernelThread *t_beta = thread_create("WorkerBeta", worker_thread_entry, &beta);
    KernelThread *t_gamma = thread_create("WorkerGamma", worker_thread_entry, &gamma);
    if (t_alpha == NULL || t_beta == NULL || t_gamma == NULL) {
        KERNEL_PANIC("Failed To Create Scheduler Worker Threads");
    }

    uint64_t start_ticks = timer_get_ticks();
    uint64_t deadline_ticks = start_ticks + 300ULL;

    /* Enable Hardware Interrupts So PIT Timer Ticks Preempt And Drive Workers. */
    cpu_enable_interrupts();

    while ((!alpha.completed || !beta.completed || !gamma.completed) &&
           timer_get_ticks() < deadline_ticks) {
        scheduler_yield();
        cpu_halt_once();
    }

    if (!alpha.completed || !beta.completed || !gamma.completed) {
        KERNEL_PANIC("Scheduler Worker Threads Timed Out Waiting For Completion");
    }

    /* Wait Until All Three Workers Have Transitioned Into THREAD_TERMINATED. */
    while ((t_alpha->state != THREAD_TERMINATED ||
            t_beta->state != THREAD_TERMINATED ||
            t_gamma->state != THREAD_TERMINATED) &&
           timer_get_ticks() < deadline_ticks) {
        scheduler_yield();
    }

    cpu_disable_interrupts();

    uint64_t elapsed_ticks = timer_get_ticks() - start_ticks;
    if (elapsed_ticks == 0ULL) {
        KERNEL_PANIC("PIT Timer Ticks Did Not Advance During Scheduler Test");
    }

    uint64_t expected_alpha = 0x10U;
    for (uint64_t i = 0ULL; i < 4ULL; i++) {
        expected_alpha = (expected_alpha * 131ULL) + i + 1ULL;
    }
    uint64_t expected_beta = 0x20U;
    for (uint64_t i = 0ULL; i < 4ULL; i++) {
        expected_beta = (expected_beta * 131ULL) + i + 1ULL;
    }
    uint64_t expected_gamma = 0x30U;
    for (uint64_t i = 0ULL; i < 3ULL; i++) {
        expected_gamma = (expected_gamma * 131ULL) + i + 1ULL;
    }

    if (alpha.checksum != expected_alpha ||
        beta.checksum != expected_beta ||
        gamma.checksum != expected_gamma) {
        KERNEL_PANIC("Worker Thread Computation Checksum Mismatch");
    }

    scheduler_log_statistics();
    scheduler_reap_terminated();

    HeapStatistics heap_after;
    heap_get_statistics(&heap_after);
    if (!heap_verify_integrity() || heap_after.allocated_block_count != heap_before.allocated_block_count) {
        KERNEL_PANIC("Scheduler Thread Reaping Leaked Heap Allocations");
    }

    serial_write_string("[DOS SCHED TEST] PASS: Verified 3 Threads, Register Context, And ");
    serial_write_dec_u64(elapsed_ticks);
    serial_write_line(" PIT Ticks");
}
