#include "AcpiPower.h"
#include "CpuControl.h"
#include "FreestandingRuntime.h"
#include "PortIO.h"
#include "Serial.h"
#include "VirtualMemoryManager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ACPI_SLP_EN_BIT (1U << 13U)

typedef struct __attribute__((packed)) AcpiRsdpDescriptor {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t extended_checksum;
    uint8_t reserved[3];
} AcpiRsdpDescriptor;

typedef struct __attribute__((packed)) AcpiSdtHeader {
    char signature[4];
    uint32_t length;
    uint8_t revision;
    uint8_t checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} AcpiSdtHeader;

typedef struct __attribute__((packed)) AcpiGenericAddress {
    uint8_t address_space_id;
    uint8_t bit_width;
    uint8_t bit_offset;
    uint8_t access_size;
    uint64_t address;
} AcpiGenericAddress;

typedef struct AcpiPowerConfig {
    bool valid;
    bool has_s5;
    uint16_t smi_cmd;
    uint8_t acpi_enable;
    uint16_t pm1a_cnt;
    uint16_t pm1b_cnt;
    uint16_t slp_typa;
    uint16_t slp_typb;
} AcpiPowerConfig;

static AcpiPowerConfig g_acpi_power;
static uint64_t g_acpi_hhdm_offset = 0ULL;

static const void *acpi_phys_to_ptr(uint64_t phys_addr) {
    /* HHDM Maps Lower 4+ GiB Physical Address Space Contiguously. */
    if (phys_addr == 0ULL || phys_addr >= 0x100000000ULL) {
        return NULL;
    }
    return (const void *)(uintptr_t)(g_acpi_hhdm_offset + phys_addr);
}

static bool acpi_checksum_ok(const uint8_t *bytes, size_t len) {
    uint8_t sum = 0U;
    for (size_t i = 0U; i < len; i++) {
        sum = (uint8_t)(sum + bytes[i]);
    }
    return sum == 0U;
}

static bool acpi_sig_match(const char *a, const char *b, size_t len) {
    for (size_t i = 0U; i < len; i++) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

static uint64_t find_rsdp_physical(const BootInformation *boot_info) {
    if (boot_info != NULL && boot_info->acpi_rsdp_address != 0ULL) {
        return boot_info->acpi_rsdp_address;
    }

    const uint16_t *ebda_seg_ptr = (const uint16_t *)acpi_phys_to_ptr(0x40EULL);
    if (ebda_seg_ptr != NULL) {
        uint64_t ebda_base = ((uint64_t)(*ebda_seg_ptr)) << 4U;
        if (ebda_base >= 0x80000ULL && ebda_base < 0xA0000ULL) {
            for (uint64_t off = 0ULL; off < 1024ULL; off += 16ULL) {
                const uint8_t *cand = (const uint8_t *)acpi_phys_to_ptr(ebda_base + off);
                if (cand != NULL && acpi_sig_match((const char *)cand, "RSD PTR ", 8U) &&
                    acpi_checksum_ok(cand, 20U)) {
                    return ebda_base + off;
                }
            }
        }
    }

    for (uint64_t addr = 0xE0000ULL; addr < 0x100000ULL; addr += 16ULL) {
        const uint8_t *cand = (const uint8_t *)acpi_phys_to_ptr(addr);
        if (cand != NULL && acpi_sig_match((const char *)cand, "RSD PTR ", 8U) &&
            acpi_checksum_ok(cand, 20U)) {
            return addr;
        }
    }
    return 0ULL;
}

static bool read_aml_integer_byte(const uint8_t *aml, size_t len, size_t *io_pos, uint16_t *out_val) {
    if (*io_pos >= len) {
        return false;
    }
    uint8_t op = aml[*io_pos];
    if (op == 0x00U) {
        *out_val = 0U;
        *io_pos += 1U;
        return true;
    }
    if (op == 0x01U) {
        *out_val = 1U;
        *io_pos += 1U;
        return true;
    }
    if (op == 0x0AU && (*io_pos + 1U) < len) {
        *out_val = (uint16_t)aml[*io_pos + 1U];
        *io_pos += 2U;
        return true;
    }
    if (op == 0x0BU && (*io_pos + 2U) < len) {
        *out_val = (uint16_t)aml[*io_pos + 1U];
        *io_pos += 3U;
        return true;
    }
    return false;
}

static bool parse_dsdt_s5(uint64_t dsdt_phys, uint16_t *out_typa, uint16_t *out_typb) {
    const AcpiSdtHeader *hdr = (const AcpiSdtHeader *)acpi_phys_to_ptr(dsdt_phys);
    if (hdr == NULL || !acpi_sig_match(hdr->signature, "DSDT", 4U) ||
        hdr->length < sizeof(AcpiSdtHeader) || hdr->length > (4U * 1024U * 1024U)) {
        return false;
    }

    const uint8_t *aml = (const uint8_t *)hdr;
    size_t len = (size_t)hdr->length;
    for (size_t pos = sizeof(AcpiSdtHeader); (pos + 8U) < len; pos++) {
        if (aml[pos] == '_' && aml[pos + 1U] == 'S' && aml[pos + 2U] == '5' && aml[pos + 3U] == '_') {
            size_t pkg = pos + 4U;
            if (pkg >= len || aml[pkg] != 0x12U) {
                continue;
            }
            pkg++;
            if (pkg >= len) {
                continue;
            }
            uint32_t pkg_len_bytes = 1U + (uint32_t)(aml[pkg] >> 6U);
            pkg += (size_t)pkg_len_bytes;
            if ((pkg + 1U) >= len) {
                continue;
            }
            /* Skip NumElements Byte Inside PackageOp. */
            pkg += 1U;
            uint16_t typa = 0U;
            uint16_t typb = 0U;
            if (!read_aml_integer_byte(aml, len, &pkg, &typa)) {
                continue;
            }
            if (!read_aml_integer_byte(aml, len, &pkg, &typb)) {
                typb = typa;
            }
            *out_typa = typa;
            *out_typb = typb;
            return true;
        }
    }
    return false;
}

static uint32_t read_u32_unaligned(const uint8_t *p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8U) |
           ((uint32_t)p[2] << 16U) |
           ((uint32_t)p[3] << 24U);
}

static uint64_t read_u64_unaligned(const uint8_t *p) {
    return (uint64_t)read_u32_unaligned(p) |
           ((uint64_t)read_u32_unaligned(p + 4U) << 32U);
}

void acpi_power_initialize(const BootInformation *boot_info) {
    memzero(&g_acpi_power, sizeof(g_acpi_power));
    g_acpi_hhdm_offset = (boot_info != NULL && boot_info->has_hhdm)
        ? boot_info->hhdm_offset
        : vmm_get_hhdm_offset();

    uint64_t rsdp_phys = find_rsdp_physical(boot_info);
    const AcpiRsdpDescriptor *rsdp = (const AcpiRsdpDescriptor *)acpi_phys_to_ptr(rsdp_phys);
    if (rsdp == NULL || !acpi_sig_match(rsdp->signature, "RSD PTR ", 8U)) {
        serial_write_line("[DOS ACPI] RSDP Unavailable; Using Legacy Power-Off Ports");
        return;
    }

    uint64_t fadt_phys = 0ULL;
    if (rsdp->revision >= 2U && rsdp->xsdt_address != 0ULL) {
        const AcpiSdtHeader *xsdt = (const AcpiSdtHeader *)acpi_phys_to_ptr(rsdp->xsdt_address);
        if (xsdt != NULL && acpi_sig_match(xsdt->signature, "XSDT", 4U) &&
            xsdt->length >= sizeof(AcpiSdtHeader) && xsdt->length <= 65536U) {
            size_t count = ((size_t)xsdt->length - sizeof(AcpiSdtHeader)) / 8U;
            const uint8_t *entries = (const uint8_t *)xsdt + sizeof(AcpiSdtHeader);
            for (size_t i = 0U; i < count; i++) {
                uint64_t tbl_phys = read_u64_unaligned(&entries[i * 8U]);
                const AcpiSdtHeader *tbl = (const AcpiSdtHeader *)acpi_phys_to_ptr(tbl_phys);
                if (tbl != NULL && acpi_sig_match(tbl->signature, "FACP", 4U)) {
                    fadt_phys = tbl_phys;
                    break;
                }
            }
        }
    }

    if (fadt_phys == 0ULL && rsdp->rsdt_address != 0U) {
        const AcpiSdtHeader *rsdt = (const AcpiSdtHeader *)acpi_phys_to_ptr((uint64_t)rsdp->rsdt_address);
        if (rsdt != NULL && acpi_sig_match(rsdt->signature, "RSDT", 4U) &&
            rsdt->length >= sizeof(AcpiSdtHeader) && rsdt->length <= 65536U) {
            size_t count = ((size_t)rsdt->length - sizeof(AcpiSdtHeader)) / 4U;
            const uint8_t *entries = (const uint8_t *)rsdt + sizeof(AcpiSdtHeader);
            for (size_t i = 0U; i < count; i++) {
                uint64_t tbl_phys = (uint64_t)read_u32_unaligned(&entries[i * 4U]);
                const AcpiSdtHeader *tbl = (const AcpiSdtHeader *)acpi_phys_to_ptr(tbl_phys);
                if (tbl != NULL && acpi_sig_match(tbl->signature, "FACP", 4U)) {
                    fadt_phys = tbl_phys;
                    break;
                }
            }
        }
    }

    const AcpiSdtHeader *fadt_hdr = (const AcpiSdtHeader *)acpi_phys_to_ptr(fadt_phys);
    if (fadt_hdr == NULL || fadt_hdr->length < 76U) {
        serial_write_line("[DOS ACPI] FADT Not Found; Using Legacy Power-Off Ports");
        return;
    }

    const uint8_t *fadt = (const uint8_t *)fadt_hdr;
    uint32_t dsdt32 = read_u32_unaligned(&fadt[40]);
    uint32_t smi_cmd = read_u32_unaligned(&fadt[48]);
    uint8_t acpi_en = fadt[52];
    uint32_t pm1a = read_u32_unaligned(&fadt[64]);
    uint32_t pm1b = read_u32_unaligned(&fadt[68]);

    uint64_t dsdt_phys = (uint64_t)dsdt32;
    if (fadt_hdr->length >= 148U) {
        uint64_t x_dsdt = read_u64_unaligned(&fadt[140]);
        if (x_dsdt != 0ULL) {
            dsdt_phys = x_dsdt;
        }
    }
    if (fadt_hdr->length >= 184U && fadt[172] == 1U) {
        uint64_t x_pm1a = read_u64_unaligned(&fadt[176]);
        if (x_pm1a != 0ULL && x_pm1a <= 0xFFFFULL) {
            pm1a = (uint32_t)x_pm1a;
        }
    }

    g_acpi_power.smi_cmd = (smi_cmd <= 0xFFFFU) ? (uint16_t)smi_cmd : 0U;
    g_acpi_power.acpi_enable = acpi_en;
    g_acpi_power.pm1a_cnt = (pm1a <= 0xFFFFU) ? (uint16_t)pm1a : 0U;
    g_acpi_power.pm1b_cnt = (pm1b <= 0xFFFFU) ? (uint16_t)pm1b : 0U;
    g_acpi_power.valid = (g_acpi_power.pm1a_cnt != 0U);

    if (parse_dsdt_s5(dsdt_phys, &g_acpi_power.slp_typa, &g_acpi_power.slp_typb)) {
        g_acpi_power.has_s5 = true;
    }

    serial_write_string("[DOS ACPI] FADT Ready: PM1a=");
    serial_write_hex_u64((uint64_t)g_acpi_power.pm1a_cnt);
    serial_write_string(" SMI=");
    serial_write_hex_u64((uint64_t)g_acpi_power.smi_cmd);
    serial_write_string(" S5_TYPa=");
    serial_write_dec_u64((uint64_t)g_acpi_power.slp_typa);
    serial_write_line("");
}

__attribute__((noreturn))
void acpi_power_shutdown(void) {
    cpu_disable_interrupts();
    serial_write_line("[DOS POWER] Power Off Requested Via System Call; Halting Platform...");

    if (g_acpi_power.valid && g_acpi_power.pm1a_cnt != 0U) {
        if ((port_in_u16(g_acpi_power.pm1a_cnt) & 1U) == 0U &&
            g_acpi_power.smi_cmd != 0U &&
            g_acpi_power.acpi_enable != 0U) {
            port_out_u8(g_acpi_power.smi_cmd, g_acpi_power.acpi_enable);
            for (uint32_t spin = 0U; spin < 100000U; spin++) {
                if ((port_in_u16(g_acpi_power.pm1a_cnt) & 1U) != 0U) {
                    break;
                }
                port_io_wait();
            }
        }

        if (g_acpi_power.has_s5) {
            uint16_t val_a = (uint16_t)(((g_acpi_power.slp_typa & 0x7U) << 10U) | ACPI_SLP_EN_BIT);
            port_out_u16(g_acpi_power.pm1a_cnt, val_a);
            port_out_u16(g_acpi_power.pm1a_cnt, (uint16_t)(val_a | 1U));
            if (g_acpi_power.pm1b_cnt != 0U) {
                uint16_t val_b = (uint16_t)(((g_acpi_power.slp_typb & 0x7U) << 10U) | ACPI_SLP_EN_BIT);
                port_out_u16(g_acpi_power.pm1b_cnt, val_b);
            }
        }
    }

    /* Fallbacks For QEMU Q35, QEMU PIIX4, Bochs, And VirtualBox PIIX4/ICH9 Chipsets. */
    port_out_u16(0x0604U, 0x2000U);
    port_out_u16(0xB004U, 0x2000U);
    port_out_u16(0x4004U, 0x3400U);
    port_out_u16(0x4004U, 0x2000U);
    port_out_u16(0x4004U, 0x3C00U);
    cpu_halt_forever();
}
