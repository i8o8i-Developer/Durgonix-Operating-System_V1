# DOS V1 Basic Device Drivers

## Device Driver Architecture

Every Device Driver In **DOS V1** Exposes A Defined Initialization Interface Returning A `DriverStatus` Code And Registers Its Outcome With `Kernel/Drivers/DeviceDriver.c`:

- `DRIVER_STATUS_OK`: Hardware Detected, Initialized, And Verified.
- `DRIVER_STATUS_NOT_PRESENT`: Expected Virtual Or Physical Controller Not Found On This System.
- `DRIVER_STATUS_INIT_FAILED`: Hardware Present But Self-Test Or Configuration Failed.
- `DRIVER_STATUS_INVALID_ARG`: Invalid Caller Argument Rejected.
- `DRIVER_STATUS_IO_ERROR`: Hardware Reported An I/O Error During Operation.
- `DRIVER_STATUS_TIMEOUT`: Hardware Register Poll Exceeded Bounded Timeout.

Initialization Failures For Optional Or Unattached Devices Are Reported Clearly Over COM1 Rather Than Silently Ignored Or Crashing Unrelated Subsystems.

## Implemented Drivers (QEMU `q35` Hardware Model)

### 1. Serial Console (`COM1`, `0x3F8`)

- **Interface:** `Kernel/Include/Serial.h` (`serial_driver_init()`, `serial_write_*()`, `serial_try_read_char()`).
- **Hardware Model:** `16550A` UART At I/O Ports `0x3F8..0x3FF`, Configured At `115200` Baud `8N1` With Loopback Probe And Non-Blocking RX Polling (`LSR` Bit `0`).

### 2. Platform Timer (`8253`/`8254` PIT)

- **Interface:** `Kernel/Include/Timer.h` (`timer_driver_init()`, `timer_get_ticks()`, `timer_get_uptime_ms()`, `timer_sleep_ticks()`).
- **Hardware Model:** PIT Channel `0` (`0x40`/`0x43`) At `100 Hz`, Routed Through `8259` PIC IRQ `0` (IDT Vector `32`).

### 3. Keyboard Input (`i8042` PS/2 Controller)

- **Interface:** `Kernel/Include/Keyboard.h` (`keyboard_driver_init()`, `keyboard_read_event()`, `keyboard_read_char()`, `keyboard_process_scancode_byte()`).
- **Hardware Model:** `i8042` Data (`0x60`) And Status (`0x64`) Ports On IRQ `1` (IDT Vector `33`), Decoding Scancode Set `1` Into A `64`-Entry Ring Buffer.

### 4. PCI Configuration Enumeration

- **Interface:** `Kernel/Include/Pci.h` (`pci_driver_init()`, `pci_config_read_u32()`, `pci_config_write_u32()`, `pci_find_device_by_class()`).
- **Hardware Model:** PCI Configuration Mechanism #1 (`0xCF8` Address Port, `0xCFC` Data Port), Scanning Multi-Function Devices And PCI-To-PCI Bridges Without Assuming Specific Physical Bus Layouts.

### 5. Block Storage (`ICH9` AHCI SATA + `BlockDevice`)

- **Interface:** `Kernel/Include/BlockDevice.h` (`BlockDevice` Abstraction With `read_sectors` / `write_sectors` And `block_device_get_primary()`).
- **Hardware Model:** PCI Mass Storage Controller Class `0x01`, Subclass `0x06`, ProgIF `0x01` (AHCI `1.x` On QEMU `q35`). Maps `BAR5` (`ABAR`) Uncached (`VMM_FLAG_NO_CACHE`), Allocates `4 KiB` DMA Command/FIS/Bounce Frames From PMM, Identifies Attached SATA Disks (`0xEC`), And Performs `READ DMA EXT` (`0x25`) / `WRITE DMA EXT` (`0x35`). Note That Physical Systems Using NVMe Or Non-AHCI Controllers Require Dedicated Drivers In Later Milestones.
