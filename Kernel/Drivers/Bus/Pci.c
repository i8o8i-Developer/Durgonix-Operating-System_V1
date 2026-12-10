#include "Pci.h"
#include "FreestandingRuntime.h"
#include "PortIO.h"
#include "Serial.h"

#include <stddef.h>

#define PCI_CONFIG_ADDRESS_PORT 0xCF8U
#define PCI_CONFIG_DATA_PORT    0xCFCU
#define PCI_INVALID_VENDOR      0xFFFFU
#define PCI_HEADER_TYPE_BRIDGE  0x01U

static PciDeviceInfo g_pci_devices[MAX_PCI_DEVICES];
static uint64_t g_pci_device_count = 0ULL;
static uint8_t g_bus_visited[32];

static uint32_t build_config_address(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset) {
    return (1U << 31U) |
           ((uint32_t)bus << 16U) |
           ((uint32_t)(slot & 0x1FU) << 11U) |
           ((uint32_t)(function & 0x07U) << 8U) |
           ((uint32_t)(offset & 0xFCU));
}

uint32_t pci_config_read_u32(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset) {
    port_out_u32(PCI_CONFIG_ADDRESS_PORT, build_config_address(bus, slot, function, offset));
    return port_in_u32(PCI_CONFIG_DATA_PORT);
}

void pci_config_write_u32(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset, uint32_t value) {
    port_out_u32(PCI_CONFIG_ADDRESS_PORT, build_config_address(bus, slot, function, offset));
    port_out_u32(PCI_CONFIG_DATA_PORT, value);
}

uint16_t pci_config_read_u16(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset) {
    uint32_t word32 = pci_config_read_u32(bus, slot, function, offset);
    uint8_t shift = (uint8_t)((offset & 2U) * 8U);
    return (uint16_t)((word32 >> shift) & 0xFFFFU);
}

void pci_config_write_u16(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset, uint16_t value) {
    uint32_t word32 = pci_config_read_u32(bus, slot, function, offset);
    uint8_t shift = (uint8_t)((offset & 2U) * 8U);
    uint32_t mask = (uint32_t)0xFFFFU << shift;
    word32 = (word32 & ~mask) | ((uint32_t)value << shift);
    pci_config_write_u32(bus, slot, function, offset, word32);
}

static bool mark_bus_visited(uint8_t bus) {
    uint8_t byte_idx = (uint8_t)(bus >> 3U);
    uint8_t bit_mask = (uint8_t)(1U << (bus & 7U));
    if ((g_bus_visited[byte_idx] & bit_mask) != 0U) {
        return false;
    }
    g_bus_visited[byte_idx] |= bit_mask;
    return true;
}

static void scan_pci_bus(uint8_t bus);

static void inspect_pci_function(uint8_t bus, uint8_t slot, uint8_t function) {
    uint32_t id_reg = pci_config_read_u32(bus, slot, function, 0x00U);
    uint16_t vendor_id = (uint16_t)(id_reg & 0xFFFFU);
    if (vendor_id == PCI_INVALID_VENDOR) {
        return;
    }

    uint16_t device_id = (uint16_t)((id_reg >> 16U) & 0xFFFFU);
    uint32_t class_reg = pci_config_read_u32(bus, slot, function, 0x08U);
    uint32_t hdr_reg = pci_config_read_u32(bus, slot, function, 0x0CU);
    uint32_t irq_reg = pci_config_read_u32(bus, slot, function, 0x3CU);

    uint8_t header_type = (uint8_t)((hdr_reg >> 16U) & 0xFFU);
    uint8_t base_header_type = (uint8_t)(header_type & 0x7FU);

    if (g_pci_device_count < MAX_PCI_DEVICES) {
        PciDeviceInfo *dev = &g_pci_devices[g_pci_device_count];
        dev->bus = bus;
        dev->slot = slot;
        dev->function = function;
        dev->vendor_id = vendor_id;
        dev->device_id = device_id;
        dev->revision_id = (uint8_t)(class_reg & 0xFFU);
        dev->prog_if = (uint8_t)((class_reg >> 8U) & 0xFFU);
        dev->subclass = (uint8_t)((class_reg >> 16U) & 0xFFU);
        dev->class_code = (uint8_t)((class_reg >> 24U) & 0xFFU);
        dev->header_type = header_type;
        dev->interrupt_line = (uint8_t)(irq_reg & 0xFFU);

        uint8_t bar_count = (base_header_type == 0x00U) ? 6U : 2U;
        for (uint8_t b = 0U; b < 6U; b++) {
            dev->bar[b] = (b < bar_count)
                ? pci_config_read_u32(bus, slot, function, (uint8_t)(0x10U + (b * 4U)))
                : 0U;
        }
        g_pci_device_count++;
    }

    if (base_header_type == PCI_HEADER_TYPE_BRIDGE) {
        uint32_t bridge_buses = pci_config_read_u32(bus, slot, function, 0x18U);
        uint8_t secondary_bus = (uint8_t)((bridge_buses >> 8U) & 0xFFU);
        if (secondary_bus != 0U) {
            scan_pci_bus(secondary_bus);
        }
    }
}

static void scan_pci_bus(uint8_t bus) {
    if (!mark_bus_visited(bus)) {
        return;
    }

    for (uint8_t slot = 0U; slot < 32U; slot++) {
        uint32_t id0 = pci_config_read_u32(bus, slot, 0U, 0x00U);
        if ((uint16_t)(id0 & 0xFFFFU) == PCI_INVALID_VENDOR) {
            continue;
        }

        inspect_pci_function(bus, slot, 0U);

        uint32_t hdr0 = pci_config_read_u32(bus, slot, 0U, 0x0CU);
        uint8_t header_type = (uint8_t)((hdr0 >> 16U) & 0xFFU);
        if ((header_type & 0x80U) != 0U) {
            for (uint8_t func = 1U; func < 8U; func++) {
                inspect_pci_function(bus, slot, func);
            }
        }
    }
}

static const char *pci_class_name(uint8_t class_code, uint8_t subclass) {
    switch (class_code) {
        case 0x01U:
            return (subclass == 0x06U) ? "SATA AHCI Storage" : "Mass Storage";
        case 0x02U:
            return "Network Controller";
        case 0x03U:
            return "Display Controller";
        case 0x04U:
            return "Multimedia Controller";
        case 0x06U:
            if (subclass == 0x00U) {
                return "Host Bridge";
            }
            if (subclass == 0x01U) {
                return "ISA Bridge";
            }
            if (subclass == 0x04U) {
                return "PCI-To-PCI Bridge";
            }
            return "Bridge Device";
        case 0x0CU:
            return "Serial Bus Controller";
        default:
            return "Other PCI Device";
    }
}

DriverStatus pci_driver_init(void) {
    memzero(g_pci_devices, sizeof(g_pci_devices));
    memzero(g_bus_visited, sizeof(g_bus_visited));
    g_pci_device_count = 0ULL;

    uint16_t host_vendor = pci_config_read_u16(0U, 0U, 0U, 0x00U);
    if (host_vendor == PCI_INVALID_VENDOR) {
        driver_registry_record("PCI Bus", "Bus", DRIVER_STATUS_NOT_PRESENT, "Mechanism #1 Host Bridge Missing");
        return DRIVER_STATUS_NOT_PRESENT;
    }

    scan_pci_bus(0U);
    driver_registry_record("PCI Bus", "Bus", DRIVER_STATUS_OK, "Configuration Mechanism #1");
    return DRIVER_STATUS_OK;
}

uint64_t pci_get_device_count(void) {
    return g_pci_device_count;
}

const PciDeviceInfo *pci_get_device(uint64_t index) {
    if (index >= g_pci_device_count) {
        return NULL;
    }
    return &g_pci_devices[index];
}

const PciDeviceInfo *pci_find_device_by_class(uint8_t class_code, uint8_t subclass, int16_t prog_if) {
    for (uint64_t i = 0ULL; i < g_pci_device_count; i++) {
        const PciDeviceInfo *dev = &g_pci_devices[i];
        if (dev->class_code == class_code && dev->subclass == subclass) {
            if (prog_if < 0 || dev->prog_if == (uint8_t)prog_if) {
                return dev;
            }
        }
    }
    return NULL;
}

void pci_log_devices(void) {
    serial_write_string("[DOS PCI] Enumerated Devices: ");
    serial_write_dec_u64(g_pci_device_count);
    serial_write_line("");

    for (uint64_t i = 0ULL; i < g_pci_device_count; i++) {
        const PciDeviceInfo *dev = &g_pci_devices[i];
        serial_write_string("  [PCI ");
        serial_write_dec_u64((uint64_t)dev->bus);
        serial_write_string(":");
        serial_write_dec_u64((uint64_t)dev->slot);
        serial_write_string(".");
        serial_write_dec_u64((uint64_t)dev->function);
        serial_write_string("] Vendor=");
        serial_write_hex_u64((uint64_t)dev->vendor_id);
        serial_write_string(" Device=");
        serial_write_hex_u64((uint64_t)dev->device_id);
        serial_write_string(" Class=");
        serial_write_hex_u64(((uint64_t)dev->class_code << 16U) |
                             ((uint64_t)dev->subclass << 8U) |
                             (uint64_t)dev->prog_if);
        serial_write_string(" : ");
        serial_write_line(pci_class_name(dev->class_code, dev->subclass));
    }
}
