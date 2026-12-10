#ifndef DOS_X86_64_CPUID_H
#define DOS_X86_64_CPUID_H

#include <stdbool.h>
#include <stdint.h>

typedef struct CpuFeatures {
    bool cpuid_supported;
    uint32_t max_basic_leaf;
    uint32_t max_extended_leaf;
    char vendor[13];
    char brand[49];
    uint8_t stepping;
    uint8_t model;
    uint8_t family;
    bool has_apic;
    bool has_x2apic;
    bool has_tsc;
    bool has_msr;
    bool has_pae;
    bool has_sse;
    bool has_sse2;
    bool has_rdrand;
    bool has_nx;
    bool has_1gb_pages;
    bool has_syscall;
    bool has_smep;
    bool has_smap;
} CpuFeatures;

bool cpuid_is_supported(void);
void cpuid_query(uint32_t leaf, uint32_t subleaf,
                 uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx);
void cpuid_detect_features(CpuFeatures *features);
void cpuid_log_features(const CpuFeatures *features);

#endif
