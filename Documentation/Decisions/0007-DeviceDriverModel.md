# ADR 0007: Device Driver Registry And Q35 AHCI Block Model

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 7

## Context

Milestone 7 Requires Defined Interfaces, Explicit Failure Reporting, And Repeatable QEMU Tests For Serial, Timer, Keyboard, PCI Enumeration, And Block Device Drivers.

## Decision

1. **Central Driver Registry (`DeviceDriver.h`):**
   - Standardize A `DriverStatus` Enum And `driver_registry_record()` So Every Driver Explicitly Reports `OK`, `NOT_PRESENT`, Or Error Status Rather Than Failing Silently.
2. **Scancode Set `1` PS/2 Driver With Injectable Decoder:**
   - Expose `keyboard_process_scancode_byte()` Alongside The IRQ `1` Handler So Automated QEMU Tests Can Verify Key Decoding And Ring-Buffer Behavior Deterministically Without Manual Keystrokes.
3. **PCI Mechanism #1 (`0xCF8`/`0xCFC`) Enumeration:**
   - Enumerate PCI Devices And Bridges Dynamically And Use Class/Subclass Matching (`0x01`/`0x06`/`0x01`) To Locate Storage Controllers.
4. **ICH9 AHCI SATA Block Driver Behind `BlockDevice`:**
   - Target QEMU `q35`'s Native AHCI SATA Controller Rather Than Legacy ISA IDE So No Machine-Type Workaround Is Needed, While Keeping `BlockDevice` Agnostic For Milestone 8 (`DFS V1`).
   - Test Disk Operations Strictly Against A Disposable Image (`Build/TestDisk.img`).

## Consequences

- **Positive:**
  - Exercises PMM, VMM Uncached MMIO Mapping, Heap, PIC/IDT IRQs, And PCI Together In Real QEMU Hardware Emulation.
  - Cleanly Separates Generic `BlockDevice` Sector I/O From AHCI Controller Internals.
- **Negative / Limitations:**
  - Non-AHCI Controllers (NVMe, VirtIO-Blk, USB Mass Storage) Are Not Yet Supported And Must Not Be Claimed Supported.
