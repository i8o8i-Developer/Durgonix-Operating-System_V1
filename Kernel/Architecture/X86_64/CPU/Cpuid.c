#include "Cpuid.h"
#include "FreestandingRuntime.h"
#include "Serial.h"

#include <stddef.h>

#define EFLAGS_CPUID_BIT (1ULL << 21)

bool cpuid_is_supported(void) {
    uint64_t original_rflags = 0;
    uint64_t toggled_rflags = 0;

    __asm__ volatile(
        "pushfq\n\t"
        "pop %0\n\t"
        "mov %0, %1\n\t"
        "xor %2, %1\n\t"
        "push %1\n\t"
        "popfq\n\t"
        "pushfq\n\t"
        "pop %1\n\t"
        "push %0\n\t"
        "popfq\n\t"
        : "=&r"(original_rflags), "=&r"(toggled_rflags)
        : "r"(EFLAGS_CPUID_BIT)
        : "cc"
    );

    return ((original_rflags ^ toggled_rflags) & EFLAGS_CPUID_BIT) != 0ULL;
}

void cpuid_query(uint32_t leaf, uint32_t subleaf,
                 uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx) {
    uint32_t out_eax = 0;
    uint32_t out_ebx = 0;
    uint32_t out_ecx = 0;
    uint32_t out_edx = 0;

    __asm__ volatile(
        "cpuid"
        : "=a"(out_eax), "=b"(out_ebx), "=c"(out_ecx), "=d"(out_edx)
        : "a"(leaf), "c"(subleaf)
    );

    if (eax != NULL) {
        *eax = out_eax;
    }
    if (ebx != NULL) {
        *ebx = out_ebx;
    }
    if (ecx != NULL) {
        *ecx = out_ecx;
    }
    if (edx != NULL) {
        *edx = out_edx;
    }
}

void cpuid_detect_features(CpuFeatures *features) {
    if (features == NULL) {
        return;
    }

    memset(features, 0, sizeof(*features));
    features->cpuid_supported = cpuid_is_supported();
    if (!features->cpuid_supported) {
        return;
    }

    uint32_t eax = 0;
    uint32_t ebx = 0;
    uint32_t ecx = 0;
    uint32_t edx = 0;

    /* Leaf 0: Max basic leaf and 12-byte vendor ID (EBX, EDX, ECX). */
    cpuid_query(0U, 0U, &eax, &ebx, &ecx, &edx);
    features->max_basic_leaf = eax;
    memcpy(&features->vendor[0], &ebx, 4U);
    memcpy(&features->vendor[4], &edx, 4U);
    memcpy(&features->vendor[8], &ecx, 4U);
    features->vendor[12] = '\0';

    if (features->max_basic_leaf >= 1U) {
        cpuid_query(1U, 0U, &eax, &ebx, &ecx, &edx);
        features->stepping = (uint8_t)(eax & 0x0FU);

        uint8_t base_model = (uint8_t)((eax >> 4U) & 0x0FU);
        uint8_t base_family = (uint8_t)((eax >> 8U) & 0x0FU);
        uint8_t ext_model = (uint8_t)((eax >> 16U) & 0x0FU);
        uint8_t ext_family = (uint8_t)((eax >> 20U) & 0xFFU);

        features->family = (base_family == 0x0FU)
            ? (uint8_t)(base_family + ext_family)
            : base_family;
        features->model = (base_family == 0x06U || base_family == 0x0FU)
            ? (uint8_t)((ext_model << 4U) | base_model)
            : base_model;

        features->has_tsc = (edx & (1U << 4U)) != 0U;
        features->has_msr = (edx & (1U << 5U)) != 0U;
        features->has_pae = (edx & (1U << 6U)) != 0U;
        features->has_apic = (edx & (1U << 9U)) != 0U;
        features->has_sse = (edx & (1U << 25U)) != 0U;
        features->has_sse2 = (edx & (1U << 26U)) != 0U;

        features->has_x2apic = (ecx & (1U << 21U)) != 0U;
        features->has_rdrand = (ecx & (1U << 30U)) != 0U;
    }

    if (features->max_basic_leaf >= 7U) {
        cpuid_query(7U, 0U, &eax, &ebx, &ecx, &edx);
        features->has_smep = (ebx & (1U << 7U)) != 0U;
        features->has_smap = (ebx & (1U << 20U)) != 0U;
    }

    cpuid_query(0x80000000U, 0U, &eax, &ebx, &ecx, &edx);
    features->max_extended_leaf = eax;

    if (features->max_extended_leaf >= 0x80000001U) {
        cpuid_query(0x80000001U, 0U, &eax, &ebx, &ecx, &edx);
        features->has_syscall = (edx & (1U << 11U)) != 0U;
        features->has_nx = (edx & (1U << 20U)) != 0U;
        features->has_1gb_pages = (edx & (1U << 26U)) != 0U;
    }

    if (features->max_extended_leaf >= 0x80000004U) {
        for (uint32_t idx = 0; idx < 3U; idx++) {
            cpuid_query(0x80000002U + idx, 0U, &eax, &ebx, &ecx, &edx);
            size_t offset = (size_t)idx * 16U;
            memcpy(&features->brand[offset + 0U], &eax, 4U);
            memcpy(&features->brand[offset + 4U], &ebx, 4U);
            memcpy(&features->brand[offset + 8U], &ecx, 4U);
            memcpy(&features->brand[offset + 12U], &edx, 4U);
        }
        features->brand[48] = '\0';
    }
}

static void log_flag_if_present(bool present, const char *label) {
    if (present) {
        serial_write_string(" ");
        serial_write_string(label);
    }
}

void cpuid_log_features(const CpuFeatures *features) {
    if (features == NULL) {
        return;
    }

    if (!features->cpuid_supported) {
        serial_write_line("[DOS] CPUID: Not Supported");
        return;
    }

    serial_write_string("[DOS] CPUID Vendor: ");
    serial_write_line(features->vendor);

    if (features->brand[0] != '\0') {
        const char *brand = features->brand;
        while (*brand == ' ') {
            brand++;
        }
        serial_write_string("[DOS] CPUID Brand: ");
        serial_write_line(brand);
    }

    serial_write_string("[DOS] CPUID Family/Model/Stepping: ");
    serial_write_dec_u64((uint64_t)features->family);
    serial_write_string("/");
    serial_write_dec_u64((uint64_t)features->model);
    serial_write_string("/");
    serial_write_dec_u64((uint64_t)features->stepping);
    serial_write_line("");

    serial_write_string("[DOS] CPUID Features:");
    log_flag_if_present(features->has_apic, "APIC");
    log_flag_if_present(features->has_x2apic, "x2APIC");
    log_flag_if_present(features->has_tsc, "TSC");
    log_flag_if_present(features->has_msr, "MSR");
    log_flag_if_present(features->has_pae, "PAE");
    log_flag_if_present(features->has_sse, "SSE");
    log_flag_if_present(features->has_sse2, "SSE2");
    log_flag_if_present(features->has_nx, "NX");
    log_flag_if_present(features->has_syscall, "SYSCALL");
    log_flag_if_present(features->has_1gb_pages, "1GB_PAGES");
    log_flag_if_present(features->has_smep, "SMEP");
    log_flag_if_present(features->has_smap, "SMAP");
    log_flag_if_present(features->has_rdrand, "RDRAND");
    serial_write_line("");
}
