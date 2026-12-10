#ifndef DOS_X86_64_ARCH_TYPES_H
#define DOS_X86_64_ARCH_TYPES_H

#include <stdint.h>

/*
 * Must Match The Exact Register Push Order In InterruptStubs.asm:
 * General-Purpose Registers Pushed First (R15..RAX), Followed By vector,
 * error_code, And The CPU Interrupt Stack Frame (RIP..SS).
 */
typedef struct InterruptFrame {
    uint64_t r15;
    uint64_t r14;
    uint64_t r13;
    uint64_t r12;
    uint64_t r11;
    uint64_t r10;
    uint64_t r9;
    uint64_t r8;
    uint64_t rbp;
    uint64_t rdi;
    uint64_t rsi;
    uint64_t rdx;
    uint64_t rcx;
    uint64_t rbx;
    uint64_t rax;
    uint64_t vector;
    uint64_t error_code;
    uint64_t rip;
    uint64_t cs;
    uint64_t rflags;
    uint64_t rsp;
    uint64_t ss;
} InterruptFrame;

static inline uint64_t cpu_read_cr0(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr0, %0" : "=r"(value));
    return value;
}

static inline uint64_t cpu_read_cr2(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr2, %0" : "=r"(value));
    return value;
}

static inline uint64_t cpu_read_cr3(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr3, %0" : "=r"(value));
    return value;
}

static inline uint64_t cpu_read_cr4(void) {
    uint64_t value;
    __asm__ volatile("mov %%cr4, %0" : "=r"(value));
    return value;
}

#define IA32_EFER_MSR     0xC0000080U
#define IA32_STAR_MSR     0xC0000081U
#define IA32_LSTAR_MSR    0xC0000082U
#define IA32_FMASK_MSR    0xC0000084U
#define IA32_EFER_SCE_BIT (1ULL << 0)
#define IA32_EFER_NXE_BIT (1ULL << 11)
#define CR0_WP_BIT        (1ULL << 16)
#define CR4_LA57_BIT      (1ULL << 12)

static inline uint16_t cpu_read_cs(void) {
    uint16_t value;
    __asm__ volatile("mov %%cs, %0" : "=r"(value));
    return value;
}

static inline uint16_t cpu_read_ss(void) {
    uint16_t value;
    __asm__ volatile("mov %%ss, %0" : "=r"(value));
    return value;
}

static inline void cpu_write_cr0(uint64_t value) {
    __asm__ volatile("mov %0, %%cr0" : : "r"(value) : "memory");
}

static inline void cpu_write_cr3(uint64_t pml4_physical_address) {
    __asm__ volatile("mov %0, %%cr3" : : "r"(pml4_physical_address) : "memory");
}

static inline void cpu_invlpg(uint64_t virtual_address) {
    __asm__ volatile("invlpg (%0)" : : "r"(virtual_address) : "memory");
}

static inline uint64_t cpu_read_msr(uint32_t msr_id) {
    uint32_t low = 0U;
    uint32_t high = 0U;
    __asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr_id));
    return ((uint64_t)high << 32U) | (uint64_t)low;
}

static inline void cpu_write_msr(uint32_t msr_id, uint64_t value) {
    uint32_t low = (uint32_t)(value & 0xFFFFFFFFULL);
    uint32_t high = (uint32_t)((value >> 32U) & 0xFFFFFFFFULL);
    __asm__ volatile("wrmsr" : : "c"(msr_id), "a"(low), "d"(high) : "memory");
}

#endif
