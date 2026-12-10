#ifndef DOS_X86_64_CPU_CONTROL_H
#define DOS_X86_64_CPU_CONTROL_H

__attribute__((noreturn))
void cpu_halt_forever(void);

static inline void cpu_disable_interrupts(void) {
    __asm__ volatile("cli");
}

#endif
