# DOS V1 Bootable Image, Safe Installation, And Recovery Guide

## Bootable Media Architecture

**DOS V1** Generates Both:

1. **Bootable UEFI Hybrid ISO (`Build/DOSV1.iso`):**
   - Packages A FAT EFI System Partition (`Build/EfiBoot.img`) As An El Torito No-Emulation UEFI Boot Image Containing:
     - `\EFI\BOOT\BOOTX64.EFI` — Custom DOS PE32+ UEFI Bootloader (`Boot/Uefi/`).
     - `\boot\Kernel.elf` — Primary Higher-Half `x86_64` Kernel.
     - `\boot\Kernel.bak` — Identical Recovery Kernel Fallback Copy.
2. **GPT Bootable Disk Image (`Build/DOSBootableDisk.img`) & Safe Installer (`Scripts/InstallDOS.sh`):**
   - Partition `1` (`EF00`, `16 MiB` `FAT16` ESP; `EfiBoot.img` For El Torito Uses `FAT12`): Holds `\EFI\BOOT\BOOTX64.EFI`, `\boot\Kernel.elf`, And `\boot\Kernel.bak`.
   - Partition `2` (`DFS V1` Root Image): Holds `/Readme.txt` And `/System/{HelloUser,FaultUser,NetTest,Shell,Desktop}.elf`.
3. **VirtualBox Deterministic-UUID Disks (`Build/TestDisk.vdi`, `Build/DOSBootableDisk.vdi`):**
   - Built Via `make vdi` (And `make all` For `TestDisk.vdi`) Using `Scripts/ConvertToVdi.py`, Pinning A Deterministic VDI Header Creation/Modification UUID (`bec8520b-9a0c-4006-abab-4de60a54b2bd` For `TestDisk.vdi`) So Rebuilding Never Triggers `MediumWrap` UUID Mismatches In VirtualBox.

## Recoverable Boot Failure Paths

- If `\boot\Kernel.elf` Is Missing Or Fails ELF64 Validation, `BOOTX64.EFI` Prints `[DOS BOOTLOADER] WARNING:` Diagnostics To COM1 + UEFI Console And Attempts `\boot\Kernel.bak`.
- If Neither Kernel Image Can Be Loaded, `BOOTX64.EFI` Prints `[DOS BOOTLOADER] RECOVERABLE ERROR:` Explaining The Cause And Returns `EFI_NOT_FOUND` Cleanly To The UEFI Firmware / UEFI Shell Instead Of Hanging Or Triple-Faulting.

## Safe Installation Policy (`Scripts/InstallDOS.sh`)

`Scripts/InstallDOS.sh` Enforces Strict Safeguards So Host Storage Is Never Overwritten Accidentally:

1. Inspects And Rejects Any Target Path Without An Explicit `--target <path>` Argument.
2. Checks For Mounted Partitions On Real Block Devices (`/dev/*`) And Refuses To Write If Any Partition Is Currently Mounted.
3. Never Targets Any Disk Or Image Without Explicit Interactive Confirmation (`CONFIRM INSTALL TO <TARGET>`), With `--confirm-disposable-file` Restricted Strictly To Regular Non-Device `.img` Files In Build/Automation Pipelines.

## Hardware Scope (Virtual & Physical)

- **Verified Virtual Target:** QEMU `q35` (`-cpu qemu64`, OVMF `x86_64` UEFI, `1280x800` GOP Framebuffer, AHCI SATA, `E1000E`/`E1000`, `i8042` PS/2, `16550A` COM1).
- **Physical `x86_64` UEFI Requirements:** Standard `64`-Bit UEFI 2.x+ Firmware With GOP `32`-BPP Linear Framebuffer, AHCI SATA Controller (`Class 01:06:01`), And Supported Intel `82540EM`/`82574L` Ethernet If Networking Is Used. See [HardwareSupportMatrix.md](HardwareSupportMatrix.md) For Explicit Non-Claims.
