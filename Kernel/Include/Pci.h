#ifndef DOS_KERNEL_PCI_H
#define DOS_KERNEL_PCI_H

#include "DeviceDriver.h"

#include <stdbool.h>
#include <stdint.h>

#define MAX_PCI_DEVICES 64U

typedef struct PciDeviceInfo {
    uint8_t bus;
    uint8_t slot;
    uint8_t function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t class_code;
    uint8_t subclass;
    uint8_t prog_if;
    uint8_t revision_id;
    uint8_t header_type;
    uint8_t interrupt_line;
    uint32_t bar[6];
} PciDeviceInfo;

DriverStatus pci_driver_init(void);
uint32_t pci_config_read_u32(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset);
void pci_config_write_u32(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset, uint32_t value);
uint16_t pci_config_read_u16(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset);
void pci_config_write_u16(uint8_t bus, uint8_t slot, uint8_t function, uint8_t offset, uint16_t value);
uint64_t pci_get_device_count(void);
const PciDeviceInfo *pci_get_device(uint64_t index);
const PciDeviceInfo *pci_find_device_by_class(uint8_t class_code, uint8_t subclass, int16_t prog_if);
void pci_log_devices(void);

#endif
