#ifndef DOS_KERNEL_SPINLOCK_H
#define DOS_KERNEL_SPINLOCK_H

#include "CpuControl.h"

#include <stdint.h>

typedef struct Spinlock {
    volatile uint32_t locked;
} Spinlock;

#define SPINLOCK_INIT { 0U }

static inline uint64_t spinlock_acquire_irqsave(Spinlock *lock) {
    uint64_t saved_rflags = cpu_save_and_disable_interrupts();
    while (__atomic_test_and_set(&lock->locked, __ATOMIC_ACQUIRE)) {
        cpu_pause();
    }
    return saved_rflags;
}

static inline void spinlock_release_irqrestore(Spinlock *lock, uint64_t saved_rflags) {
    __atomic_clear(&lock->locked, __ATOMIC_RELEASE);
    cpu_restore_interrupts(saved_rflags);
}

#endif
