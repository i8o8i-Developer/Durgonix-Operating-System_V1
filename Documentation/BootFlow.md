# DOS V1 Boot Flow

## Stage A Temporary Boot Flow (Limine Protocol)

During Milestones 1 Through 12, **DOS V1** Uses The Limine Bootloader (`v9.x-binary`) As A Documented, Temporary Boot Protocol Before Replacing It With A Custom UEFI Bootloader In Milestone 13.

### Sequence From Power-On To Kernel Entry

1. **UEFI Firmware (OVMF In QEMU):**
   - Initializes Virtual Hardware And Searches The Bootable ISO's EFI System Partition (`/EFI/BOOT/BOOTX64.EFI`).
2. **Temporary Bootloader (`BOOTX64.EFI` / Limine):**
   - Reads `/boot/limine/limine.conf` From The Boot Medium.
   - Locates And Parses The ELF64 Higher-Half Kernel Executable (`/boot/Kernel.elf`).
   - Scans The `.limine_requests` Section Between `limine_requests_start_marker` And `limine_requests_end_marker`.
   - Sets Up 64-Bit Long Mode, Enables Paging, Maps The Kernel Into Higher-Half Virtual Memory (`0xffffffff80000000`), Maps The Higher Half Direct Map (HHDM), And Prepares A Valid Kernel Stack.
   - Calls `ExitBootServices()` On UEFI Systems Before Transferring Control To The Kernel.
   - Jumps To The ELF Entry Point (`kernel_entry`) With Interrupts Disabled (`IF = 0`).
3. **Architecture Entry Stub (`Kernel/Architecture/X86_64/Boot/Entry.asm`):**
   - Clears The CPU Direction Flag (`cld`) Per The System V `x86_64` ABI.
   - Aligns `RSP` To A 16-Byte Boundary Before `call limine_adapter_start` So C Functions Receive Proper Stack Alignment.
   - Falls Back To An Infinite `cli; hlt` Loop If Control Ever Returns.
4. **Boot Protocol Adapter (`Kernel/Architecture/X86_64/Boot/LimineAdapter.c`):**
   - Verifies `LIMINE_BASE_REVISION_SUPPORTED`.
   - Reads Bootloader Info, Firmware Type, HHDM Offset, Memory Map Summary, And Framebuffer Metadata Without Exposing Limine Structs To The Rest Of The Kernel.
   - Populates A Bootloader-Agnostic `BootInformation` Struct And Calls `kernel_main(&boot_info)`.
5. **Kernel Core (`Kernel/Core/KernelMain.c`):**
   - Initializes The COM1 Serial Port (`0x3F8`) At 115200 Baud, 8N1.
   - Prints The DOS V1 Banner And Boot Protocol Diagnostics To COM1.
   - Enters A Clean Idle Halt Loop (`cpu_halt_forever()`).

## Bootloader Data Dependencies

The Milestone 1 Kernel Relies Only On:

- `limine_base_revision` (Base Revision 3 Verification)
- `limine_bootloader_info_request` (Optional Name/Version Diagnostics)
- `limine_firmware_type_request` (Optional UEFI/BIOS Diagnostics)
- `limine_hhdm_request` (HHDM Virtual Offset)
- `limine_memmap_request` (Physical Memory Map Entry Count And Usable Bytes)
- `limine_framebuffer_request` (Optional Framebuffer Presence And Resolution)

Every Pointer Returned By The Bootloader Is Checked For `NULL` Before Being Dereferenced.
