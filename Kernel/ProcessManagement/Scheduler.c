#include "Scheduler.h"
#include "CpuControl.h"
#include "FreestandingRuntime.h"
#include "KernelHeap.h"
#include "Panic.h"
#include "Serial.h"
#include "Spinlock.h"
#include "Timer.h"
#include "UserProcess.h"

#include <stddef.h>

extern void context_switch(uint64_t *out_old_rsp, uint64_t new_rsp);
extern void thread_trampoline(void);

static KernelThread g_bootstrap_thread;
static KernelProcess g_kernel_process;
static KernelThread *g_current_thread = NULL;
static uint64_t g_next_thread_id = 1ULL;
static uint64_t g_total_threads_created = 0ULL;
static uint64_t g_active_thread_count = 0ULL;
static uint64_t g_context_switch_count = 0ULL;
static uint32_t g_current_quantum = 0U;
static bool g_scheduler_initialized = false;
static Spinlock g_sched_lock = SPINLOCK_INIT;

static KernelThread *find_next_ready_thread_locked(void) {
    if (g_current_thread == NULL) {
        return NULL;
    }

    KernelThread *cursor = g_current_thread->next;
    while (cursor != NULL && cursor != g_current_thread) {
        if (cursor->state == THREAD_READY) {
            return cursor;
        }
        cursor = cursor->next;
    }

    return NULL;
}

static void switch_to_next_irqs_off(void) {
    KernelThread *prev = g_current_thread;
    KernelThread *next = find_next_ready_thread_locked();
    if (next == NULL || next == prev) {
        return;
    }

    if (prev->state == THREAD_RUNNING) {
        prev->state = THREAD_READY;
    }

    next->state = THREAD_RUNNING;
    next->switch_count++;
    g_context_switch_count++;
    g_current_quantum = 0U;
    g_current_thread = next;

    context_switch(&prev->saved_rsp, next->saved_rsp);
}

void scheduler_thread_bootstrap(void) {
    KernelThread *current = g_current_thread;
    if (current == NULL || current->entry_point == NULL) {
        KERNEL_PANIC("Invalid Thread Bootstrap Context");
    }

    current->entry_point(current->argument);
    thread_exit();
}

void scheduler_initialize(void) {
    memzero(&g_bootstrap_thread, sizeof(g_bootstrap_thread));
    memzero(&g_kernel_process, sizeof(g_kernel_process));

    g_bootstrap_thread.thread_id = 0ULL;
    (void)cstr_copy_bounded(g_bootstrap_thread.name, "KernelMain", THREAD_NAME_MAX_LEN);
    g_bootstrap_thread.state = THREAD_RUNNING;
    g_bootstrap_thread.saved_rsp = 0ULL;
    g_bootstrap_thread.stack_base = NULL;
    g_bootstrap_thread.stack_size = 0U;
    g_bootstrap_thread.entry_point = NULL;
    g_bootstrap_thread.argument = NULL;
    g_bootstrap_thread.switch_count = 1ULL;
    g_bootstrap_thread.ticks_executed = 0ULL;
    g_bootstrap_thread.next = &g_bootstrap_thread;

    g_kernel_process.process_id = 0ULL;
    (void)cstr_copy_bounded(g_kernel_process.name, "Kernel", PROCESS_NAME_MAX_LEN);
    g_kernel_process.address_space = vmm_get_kernel_address_space();
    g_kernel_process.main_thread = &g_bootstrap_thread;

    g_current_thread = &g_bootstrap_thread;
    g_next_thread_id = 1ULL;
    g_total_threads_created = 1ULL;
    g_active_thread_count = 1ULL;
    g_context_switch_count = 0ULL;
    g_current_quantum = 0U;
    g_scheduler_initialized = true;

    timer_set_tick_callback(scheduler_on_timer_tick);
    serial_write_line("[DOS SCHED] Preemptive Round-Robin Scheduler Initialized (Quantum=20 ms)");
}

KernelThread *thread_create(const char *name, ThreadEntryFn entry_point, void *argument) {
    if (!g_scheduler_initialized || entry_point == NULL) {
        return NULL;
    }

    KernelThread *thread = (KernelThread *)kmalloc(sizeof(KernelThread));
    if (thread == NULL) {
        return NULL;
    }

    void *stack_base = kmalloc(KERNEL_THREAD_STACK_SIZE);
    if (stack_base == NULL) {
        kfree(thread);
        return NULL;
    }

    memzero(thread, sizeof(*thread));
    memzero(stack_base, KERNEL_THREAD_STACK_SIZE);

    uint64_t stack_top = (uint64_t)(uintptr_t)stack_base + (uint64_t)KERNEL_THREAD_STACK_SIZE;
    uint64_t *frame = (uint64_t *)(uintptr_t)stack_top;

    /* Build Initial Switch Frame Matching ContextSwitch.asm Pop Sequence. */
    *(--frame) = (uint64_t)(uintptr_t)thread_trampoline; /* Return Address For ret */
    *(--frame) = 0ULL;                                   /* RBP */
    *(--frame) = 0ULL;                                   /* RBX */
    *(--frame) = 0ULL;                                   /* R12 */
    *(--frame) = 0ULL;                                   /* R13 */
    *(--frame) = 0ULL;                                   /* R14 */
    *(--frame) = 0ULL;                                   /* R15 */

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_sched_lock);

    thread->thread_id = g_next_thread_id++;
    (void)cstr_copy_bounded(thread->name, (name != NULL) ? name : "Worker", THREAD_NAME_MAX_LEN);
    thread->state = THREAD_READY;
    thread->saved_rsp = (uint64_t)(uintptr_t)frame;
    thread->stack_base = stack_base;
    thread->stack_size = KERNEL_THREAD_STACK_SIZE;
    thread->entry_point = entry_point;
    thread->argument = argument;
    thread->switch_count = 0ULL;
    thread->ticks_executed = 0ULL;

    thread->next = g_current_thread->next;
    g_current_thread->next = thread;

    g_total_threads_created++;
    g_active_thread_count++;

    spinlock_release_irqrestore(&g_sched_lock, saved_rflags);
    return thread;
}

void scheduler_yield(void) {
    if (!g_scheduler_initialized) {
        return;
    }

    uint64_t saved_rflags = cpu_save_and_disable_interrupts();
    switch_to_next_irqs_off();
    cpu_restore_interrupts(saved_rflags);
}

void scheduler_on_timer_tick(uint64_t current_ticks) {
    (void)current_ticks;
    if (!g_scheduler_initialized || g_current_thread == NULL) {
        return;
    }

    g_current_thread->ticks_executed++;
    g_current_quantum++;

    /* Keep Single-Process Foreground CR3 And TSS.rsp0 Consistent While Ring 3 Executes. */
    if (user_process_get_active() != NULL) {
        return;
    }

    if (g_current_quantum >= SCHEDULER_DEFAULT_QUANTUM_TICKS) {
        switch_to_next_irqs_off();
    }
}

__attribute__((noreturn))
void thread_exit(void) {
    cpu_disable_interrupts();

    if (!g_scheduler_initialized || g_current_thread == NULL) {
        KERNEL_PANIC("thread_exit Called Before Scheduler Initialization");
    }
    if (g_current_thread == &g_bootstrap_thread) {
        KERNEL_PANIC("Bootstrap Kernel Thread Cannot Exit");
    }

    g_current_thread->state = THREAD_TERMINATED;
    if (g_active_thread_count > 0ULL) {
        g_active_thread_count--;
    }

    switch_to_next_irqs_off();
    KERNEL_PANIC("No Ready Thread Available After thread_exit");
}

void scheduler_reap_terminated(void) {
    if (!g_scheduler_initialized || g_current_thread == NULL) {
        return;
    }

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_sched_lock);

    KernelThread *prev = g_current_thread;
    KernelThread *cursor = g_current_thread->next;
    while (cursor != NULL && cursor != g_current_thread) {
        KernelThread *next_node = cursor->next;
        if (cursor->state == THREAD_TERMINATED && cursor->stack_base != NULL) {
            prev->next = next_node;
            kfree(cursor->stack_base);
            kfree(cursor);
            cursor = next_node;
            continue;
        }
        prev = cursor;
        cursor = next_node;
    }

    spinlock_release_irqrestore(&g_sched_lock, saved_rflags);
}

void scheduler_get_statistics(SchedulerStatistics *stats) {
    if (stats == NULL) {
        return;
    }

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_sched_lock);
    stats->total_threads_created = g_total_threads_created;
    stats->active_thread_count = g_active_thread_count;
    stats->context_switch_count = g_context_switch_count;
    stats->current_thread_id = (g_current_thread != NULL) ? g_current_thread->thread_id : 0ULL;
    spinlock_release_irqrestore(&g_sched_lock, saved_rflags);
}

void scheduler_log_statistics(void) {
    SchedulerStatistics stats;
    scheduler_get_statistics(&stats);

    serial_write_string("[DOS SCHED] Created=");
    serial_write_dec_u64(stats.total_threads_created);
    serial_write_string(" Active=");
    serial_write_dec_u64(stats.active_thread_count);
    serial_write_string(" ContextSwitches=");
    serial_write_dec_u64(stats.context_switch_count);
    serial_write_string(" CurrentTID=");
    serial_write_dec_u64(stats.current_thread_id);
    serial_write_line("");
}

const KernelThread *scheduler_get_current_thread(void) {
    return g_current_thread;
}

const KernelProcess *scheduler_get_kernel_process(void) {
    return &g_kernel_process;
}
