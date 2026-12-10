#ifndef DOS_KERNEL_SCHEDULER_H
#define DOS_KERNEL_SCHEDULER_H

#include "VirtualMemoryManager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define THREAD_NAME_MAX_LEN   32U
#define PROCESS_NAME_MAX_LEN  32U
#define KERNEL_THREAD_STACK_SIZE 16384U
#define SCHEDULER_DEFAULT_QUANTUM_TICKS 2U

typedef enum ThreadState {
    THREAD_READY = 0,
    THREAD_RUNNING = 1,
    THREAD_TERMINATED = 2
} ThreadState;

typedef void (*ThreadEntryFn)(void *argument);

typedef struct KernelThread {
    uint64_t thread_id;
    char name[THREAD_NAME_MAX_LEN];
    ThreadState state;
    uint64_t saved_rsp;
    void *stack_base;
    size_t stack_size;
    ThreadEntryFn entry_point;
    void *argument;
    uint64_t switch_count;
    uint64_t ticks_executed;
    struct KernelThread *next;
} KernelThread;

typedef struct KernelProcess {
    uint64_t process_id;
    char name[PROCESS_NAME_MAX_LEN];
    const AddressSpace *address_space;
    KernelThread *main_thread;
} KernelProcess;

typedef struct SchedulerStatistics {
    uint64_t total_threads_created;
    uint64_t active_thread_count;
    uint64_t context_switch_count;
    uint64_t current_thread_id;
} SchedulerStatistics;

void scheduler_initialize(void);
KernelThread *thread_create(const char *name, ThreadEntryFn entry_point, void *argument);
void scheduler_yield(void);
void scheduler_on_timer_tick(uint64_t current_ticks);
__attribute__((noreturn))
void thread_exit(void);
void scheduler_reap_terminated(void);
void scheduler_get_statistics(SchedulerStatistics *stats);
void scheduler_log_statistics(void);
const KernelThread *scheduler_get_current_thread(void);
const KernelProcess *scheduler_get_kernel_process(void);

#endif
