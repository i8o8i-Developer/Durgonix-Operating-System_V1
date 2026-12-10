# DOS V1 Boot Flow (Custom UEFI Bootloader & DOS Boot Protocol V1)

## Self-Hosting Boot Sequence (Zero Third-Party Bootloader)

Starting With Milestone 13, **DOS — Durgonix Operating System V1** Boots Directly Through Its Own Freestanding UEFI Application (`Boot/Uefi/` -> `\EFI\BOOT\BOOTX64.EFI`) Without Limine Or Any External Boot Protocol:

### Sequence From Power-On To Kernel Entry

1. **UEFI Firmware (OVMF In QEMU Or 64-Bit UEFI Hardware):**
   - Initializes Hardware, Enters 64-Bit Long Mode, Mounts The FAT EFI System Partition (From `DOSV1.iso` El Torito ESP Or GPT Boot Disk), And Executes `\EFI\BOOT\BOOTX64.EFI`.
2. **Custom DOS UEFI Bootloader (`Boot/Uefi/UefiBoot.c` + `Boot/Uefi/BootJump.asm`):**
   - Initializes Early COM1 (`0x3F8`, `115200` `8N1`) And UEFI Console Output.
   - Opens `\boot\Kernel.elf` From The Boot Volume (With Automatic Fallback To `\boot\Kernel.bak` And Clear Recoverable Diagnostics On Failure).
   - Validates `ELF64` `ET_EXEC` `EM_X86_64` Program Headers And Loads `PT_LOAD` Segments Into `EfiLoaderCode` Physical Pages.
   - Queries `EFI_GRAPHICS_OUTPUT_PROTOCOL` (`GOP`) For Linear Framebuffer Geometry And Channel Shifts.
   - Builds Kernel 4-Level Page Tables (`PML4`): Higher-Half Kernel (`0xFFFFFFFF80000000+`), HHDM (`0xFFFF800000000000+` Covering Physical RAM + GOP Framebuffer), And Lower-Half Trampoline Identity Map.
   - Finalizes The UEFI Memory Map Via `GetMemoryMap()` + `ExitBootServices()`, Translates UEFI Memory Types Into Versioned `BootInformation` (`DOS Boot Protocol V1`), And Invokes `dos_uefi_jump_to_kernel()`.
3. **Architecture Entry Stub (`Kernel/Architecture/X86_64/Boot/Entry.asm`):**
   - Masks Interrupts (`cli`), Clears `DF` (`cld`), Aligns `RSP` To 16 Bytes, And Passes `RDI` (`BootInformation *`) To `dos_boot_adapter_start()`.
4. **DOS Boot Protocol Adapter (`Kernel/Architecture/X86_64/Boot/DosBootAdapter.c`):**
   - Validates `DOS_BOOT_INFO_MAGIC`, `DOS_BOOT_INFO_VERSION` (`1`), And `struct_size`, Copies `BootInformation` Safely Into Kernel `.bss`, And Launches `kernel_main(&g_boot_info)`.
