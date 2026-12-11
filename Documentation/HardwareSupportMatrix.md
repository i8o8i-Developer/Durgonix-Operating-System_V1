# DOS V1 Hardware Support Matrix

This Document Strictly Defines Every Hardware Device Supported By **DOS — Durgonix Operating System V1**. No Driver Makes Compatibility Claims Beyond The Verified Targets Below.

## Target Platform Baseline

- **Architecture:** `x86_64` (64-Bit Long Mode, Single Processor Core `BSP`).
- **Emulated Machine:** QEMU `q35` (`-machine q35 -cpu qemu64`).
- **Firmware:** OVMF UEFI (Custom PE32+ `BOOTX64.EFI` -> `DOS Boot Protocol V1` -> `Kernel.elf`).

## Supported Hardware Matrix

| Subsystem | Driver Module | Supported Hardware / Controller | Bus / Interface | Verification Status |
|---|---|---|---|---|
| Serial Console | `Kernel/Drivers/Serial/Serial.c` | `16550A` UART (`COM1` `0x3F8`, `115200` `8N1`, `IRQ4` RX) | Legacy Port I/O | Verified In QEMU (`make test`) |
| System Timer | `Kernel/Drivers/Timer/PitTimer.c` | `8254` PIT Channel `0` (`100 Hz`, `IRQ0`) | Legacy Port I/O | Verified In QEMU (`make test`) |
| Interrupt Controller | `Kernel/Architecture/X86_64/Interrupts/Pic.c` | Dual `8259` PIC (`IRQ 0..15` Remapped To Vectors `32..47`) | Legacy Port I/O | Verified In QEMU (`make test`) |
| Real-Time Clock | `Kernel/Drivers/Timer/RtcClock.c` | `MC146818` CMOS RTC (`0x70`/`0x71`, Polled With UIP Guard) | Legacy Port I/O | Verified In QEMU (`make test`) |
| Keyboard Input | `Kernel/Drivers/Input/Ps2Keyboard.c` | `i8042` PS/2 Controller (Scancode Set `1`, `IRQ1`) | Legacy Port I/O | Verified In QEMU (`make test`) |
| Mouse Input | `Kernel/Drivers/Input/Ps2Mouse.c` | `i8042` Auxiliary PS/2 Mouse (3-Byte Stream, `IRQ12`) | Legacy Port I/O | Verified In QEMU (`make test`) |
| Framebuffer | `Kernel/Drivers/Graphics/Framebuffer.c` | UEFI/GOP `32`-BPP Linear Framebuffer (`1280x800`, Physical `0x80000000`) | Linear MMIO | Verified In QEMU (`make test`) |
| Bus Enumeration | `Kernel/Drivers/Bus/Pci.c` | PCI Configuration Mechanism `#1` (`0xCF8`/`0xCFC`) | Port I/O | Verified In QEMU (`make test`) |
| Block Storage | `Kernel/Drivers/Storage/AhciStorage.c` | Intel ICH9 AHCI SATA (`Class 01:06:01`, `0x8086:0x2922`, DMA) | PCI MMIO (`BAR5`) | Verified In QEMU (`make test`) |
| Ethernet NIC | `Kernel/Drivers/Network/E1000Net.c` | Intel `82540EM` (`0x8086:0x100E`, `e1000`) & `82574L` (`0x8086:0x10D3`, `e1000e`) | PCI MMIO (`BAR0`) | Verified In QEMU (`make test`) |

## Explicitly Unsupported Hardware (Out Of Scope For V1)

- **Network:** VirtIO-Net, Realtek `rtl8139`/`r8169`, Intel Wi-Fi, USB Ethernet, And IPv6-Only Fabrics Are **Not Supported**.
- **Storage:** NVMe, VirtIO-Blk, USB Mass Storage (xHCI), And IDE Legacy PIO Are **Not Supported**.
- **Chipset / Interrupts:** IOAPIC/x2APIC, MSI/MSI-X, SMP Multi-Core Boot, And ACPI AML Power Management Are **Not Supported**.
- **Graphics / Audio:** Hardware 3D GPU Acceleration And Intel HDA / AC97 Audio Are **Not Supported** (Only Firmware-Provided `32`-BPP Linear Framebuffer Rendering Is Supported).

## Diagnostic Policy

Every Driver Reports Explicit `DriverStatus` Outcomes (`OK`, `NOT_PRESENT`, `INIT_FAILED`, `INVALID_ARG`, `IO_ERROR`, `TIMEOUT`) Through `DeviceDriver` So Missing Or Faulting Devices Are Diagnosable Over COM1 Serial Without Silent Failures.
