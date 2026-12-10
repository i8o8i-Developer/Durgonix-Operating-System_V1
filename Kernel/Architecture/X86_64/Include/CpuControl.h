#ifndef DOS_X86_64_CPU_CONTROL_H
#define DOS_X86_64_CPU_CONTROL_H

#include <stdint.h>

__attribute__((noreturn))
void cpu_halt_forever(void);

static inline void cpu_disable_interrupts(void) {
    __asm__ volatile("cli" : : : "memory");
}

static inline void cpu_enable_interrupts(void) {
    __asm__ volatile("sti" : : : "memory");
}

static inline uint64_t cpu_save_and_disable_interrupts(void) {
    uint64_t rflags = 0ULL;
    __asm__ volatile(
        "pushfq\n\t"
        "pop %0\n\t"
        "cli"
        : "=r"(rflags)
        :
        : "memory"
    );
    return rflags;
}

static inline void cpu_restore_interrupts(uint64_t saved_rflags) {
    if ((saved_rflags & (1ULL << 9)) != 0ULL) {
        cpu_enable_interrupts();
    }
}

static inline void cpu_halt_once(void) {
    __asm__ volatile("hlt");
}

static inline void cpu_pause(void) {
    __asm__ volatile("pause");
}

#endif
