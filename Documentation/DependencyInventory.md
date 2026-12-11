# DOS V1 Third-Party And Toolchain Dependency Inventory

**Project:** DOS — Durgonix Operating System V1  
**Audit Phase:** Phase 2 — System Stabilization & Release Engineering  
**Scope:** Kernel/Bootloader Runtime Dependencies, Host Build Toolchain, Firmware Interfaces, Hardware Emulation Interfaces, And Stale Artifact Audit.

---

## 1. Executive Summary

**DOS V1 Contains Zero Third-Party Runtime C Libraries Inside Its Bootloader, Kernel, Filesystem, Or User-Space Binaries.** Limine, GRUB, `newlib`, `musl`, `lwIP`, And `ACPICA` Are All Completely Absent; Every Runtime Subsystem In `Boot/`, `Kernel/`, And `Userland/` Was Built From Scratch Within **18,238 Lines Across 121 Repository Files**.

All External Dependencies Fall Strictly Into Two Categories: **(A) Host Cross-Build & Emulation Toolchain Packages** And **(B) Standard Hardware/Firmware Binary Interfaces**. Two Missing Host Pre-Flight Checks Were Identified In `Makefile:147-162` And `Documentation/DevelopmentEnvironment.md` (`sgdisk`/`gdisk` And `python3`).

---

## 2. In-Repository Code & Assets Inventory

| Component / Asset | Location In Repository | Origin / License Posture | Notes |
| :--- | :--- | :--- | :--- |
| UEFI PE32+ Bootloader | `Boot/Uefi/UefiBoot.c`, `UefiSpec.h`, `BootJump.asm` | Original DOS Project Code | Zero `gnu-efi` Or `EDK2` Source Imports; Minimal Self-Defined `EFI_*` ABI Structs |
| Kernel Core, MM, VFS, Sched, Net | `Kernel/Core/*`, `MemoryManagement/*`, `ProcessManagement/*`, `FileSystem/*`, `Network/*`, `Architecture/*`, `Drivers/*` | Original DOS Project Code | Compiled With `-ffreestanding -nostdlib -nostdinc` |
| Durgonix File System Tooling | `Tools/MakeDfsImage.c` | Original DOS Project Code | Host C11 Utility Linking Only Host Standard C Library (`libc`) |
| Embedded `8x8` Bitmap Fonts | `Kernel/Include/ConsoleFont8x8.h`, `Userland/Include/DosFont8x8.h` | Embedded Static Bitmap Lookup Tables | Printable ASCII `0x20..0x7E` `8x8` Monochrome Glyphs; Zero External Font Parsers |
| User Runtime & GUI Library | `Userland/Runtime/*`, `Userland/Desktop/Desktop.c` | Original DOS Project Code | Directly Invokes DOS `SYSCALL` ABI; No `libc` Linkage |
| Validation & Automation Scripts | `Scripts/*.sh` (Inline `python3` In `TestShellQEMU.sh`) | Original DOS Project Code | POSIX `bash` + Python 3 Standard Library Only (`socket`, `time`, `sys`) |

---

## 3. Host Build, Packaging & Validation Toolchain (Measured Versions)

Verified Inside Host Build Environment (WSL2 `Ubuntu-24.04` `x86_64`):

| Tool Binary | Measured Version | Debian/Ubuntu Package | Role In Build / Test Pipeline | Tracked In `make check-tools`? |
| :--- | :--- | :--- | :--- | :--- |
| `gcc` | `13.3.0` (`Ubuntu 13.3.0-6ubuntu2~24.04.1`) | `gcc` | Compiles `Kernel.elf` (`-m64 -mcmodel=kernel -ffreestanding`), `BOOTX64.EFI` (`-mabi=ms`), User ELF64s, And `MakeDfsImage` | Yes (`Makefile:149`) |
| `ld` (`GNU Binutils`) | `2.42` (`GNU Binutils for Ubuntu`) | `binutils` | Links `Kernel.elf` (`elf_x86_64`) And `BOOTX64.EFI` (`-mi386pep --subsystem 10`) | Yes (`Makefile:150`) |
| `nasm` | `2.16.01` | `nasm` | Assembles `x86_64` Assembly Modules (`-f elf64`) | Yes (`Makefile:151`) |
| `make` | GNU Make (`make`) | `make` | Primary Build & Test Orchestrator | Implicit |
| `xorriso` | `1.5.6` | `xorriso` | Generates El Torito UEFI Bootable `Build/DOSV1.iso` | Yes (`Makefile:152`) |
| `mkfs.fat` | `dosfstools` | `dosfstools` | Formats `8 MiB` `Build/EfiBoot.img` FAT32 EFI System Partition | Yes (`Makefile:153`) |
| `mmd`, `mcopy`, `mdir` | `mtools` | `mtools` | Populates `EFI/BOOT/BOOTX64.EFI` + `Kernel.elf` Into FAT Image Without Loop Mounts | Yes (`Makefile:154`) |
| `sgdisk` | `1.0.10` (`GPT fdisk`) | `gdisk` | Partitions GPT Hybrid Disk Images (`Build/TestDisk.img`) With Partition 1 ESP (`EF00`) + Partition 2 DFS (`LBA 32768+`) | **No (Gap In `Makefile:155` & `DevelopmentEnvironment.md`)** |
| `qemu-system-x86_64` | `8.2.2` (`1:8.2.2+ds-0ubuntu1.20`) | `qemu-system-x86` | System Emulation (`q35`, `qemu64`, `OVMF`, `e1000e`, `ide-hd`) | Yes (`Makefile:155`) |
| `qemu-img` | `8.2.2` | `qemu-utils` | Converts Raw `Build/TestDisk.img` To VirtualBox `Build/TestDisk.vdi` (`Makefile:126`) | Implicit Via `vdi` Target |
| `OVMF` Firmware | `OVMF_CODE_4M.fd` / `OVMF_CODE.fd` / `OVMF.fd` | `ovmf` | External 64-Bit UEFI Firmware Required By `Scripts/RunQEMU.sh` & VirtualBox | Checked At Script Runtime |
| `python3` | `3.12.3` | `python3` | Runs Local Host Mock UDP Echo (`18080`), DNS (`15353`), And TCP Echo (`18081`) Servers In `Scripts/TestShellQEMU.sh:53-110` | **No (Gap In `Makefile:147`)** |
| `gdb` | `15.1` (`15.1-1ubuntu1~24.04.1`) | `gdb` | Optional Remote Kernel Debugging Over QEMU `:1234` (`.gdbinit`) | Optional (`Debugging.md`) |

---

## 4. External Firmware, Hardware & Protocol Interfaces

DOS Depends Strictly On Documented Industry-Standard Hardware/Firmware ABIs Rather Than Third-Party Software SDKs:

| Interface Standard | Consuming Component | Exact Contract / Limitation |
| :--- | :--- | :--- |
| **UEFI Specification (64-Bit x86_64)** | `Boot/Uefi/UefiBoot.c` | `EFI_SYSTEM_TABLE`, `EFI_LOADED_IMAGE_PROTOCOL`, `EFI_SIMPLE_FILE_SYSTEM_PROTOCOL`, `EFI_GRAPHICS_OUTPUT_PROTOCOL`, `GetMemoryMap`, `ExitBootServices`, ACPI RSDP `EFI_ACPI_20_TABLE_GUID` |
| **DOS Boot Protocol V1** | `Boot/Uefi/UefiBoot.c` -> `Kernel/Include/BootInfo.h` | Custom Internal ABI Replacing Legacy Limine Handoff (`DOS_BOOT_INFO_MAGIC = 0x444F53424F4F5431ULL`) — Owned 100% By Project |
| **PC/AT & `x86_64` Legacy/Core Hardware** | `Kernel/Drivers/`, `Kernel/Architecture/X86_64/` | `8259` Dual PIC, `8254` PIT, `16550` COM1 UART (`0x3F8`), `i8042` PS/2 Keyboard/Mouse, `MC146818` RTC CMOS, PCI Mechanism `#1` (`0xCF8`/`0xCFC`) |
| **AHCI 1.x SATA Controller** | `Kernel/Drivers/Storage/AhciStorage.c` | PCI Class `0x01`/`0x06`/`0x01`, HBA MMIO, Single Command Slot Polling; Requires AHCI Controller (Fails If VM Uses Legacy PIIX4 IDE Only) |
| **Intel `82540EM` / `82574L` NIC** | `Kernel/Drivers/Network/E1000Net.c` | PCI Vendor `0x8086`, Device `0x100E` (`e1000` / VirtualBox) Or `0x10D3` (`e1000e` / QEMU `q35`) |
| **VMware / QEMU `VMMouse` Backdoor** | `Kernel/Drivers/Input/Ps2Mouse.c` | I/O Port `0x5658`, Magic `0x564D5868` For Absolute Pointer Calibration Under QEMU |
| **IETF RFC Standards Subset** | `Kernel/Network/*` | IEEE 802.3 Ethernet, ARP (RFC 826), IPv4 (RFC 791), ICMP Echo (RFC 792), UDP (RFC 768), Minimal DNS (RFC 1035), Experimental Single-Socket TCP (RFC 793) |

---

## 5. Toolchain & Hygiene Findings

1. **Missing Pre-Flight Checks (`Makefile:147-162`):**
   - Add `sgdisk` (`gdisk`) And `python3` To `check-tools`, And Verify `qemu-img` Before `make vdi` Target Execution.
2. **GCC `-mabi=ms` PE32+ Linker Alignment Check (`Makefile:65-75`):**
   - `BOOTX64.EFI` Successfully Builds Today With Ubuntu `gcc 13.3.0` + `binutils 2.42` (`i386pep`). Document Exact Compiler/Binutils Tested Floor To Prevent PE Relocation Regressions On Newer Distros.
3. **Stale Pre-Refactor Binaries Observed In `Build/`:**
   - Legacy `Build/UserHello.elf` (`11,416 B`) And `Build/UserFault.elf` (`10,992 B`) Remain Leftover On Disk Alongside Current `Build/HelloUser.elf` (`21,008 B`) And `Build/FaultUser.elf` (`20,728 B`) Unless `make clean` Runs. Check `.PHONY` Cleanliness And Disk-Image Input Determinism.
4. **Documentation Sync Required (`Documentation/DevelopmentEnvironment.md`):**
   - Update Prerequisites List To Explicitly Require `gdisk` (`sgdisk`), `python3`, `dosfstools`, `mtools`, `xorriso`, `ovmf`, And `qemu-utils`.

---

## 6. Dependency Risk Verdict

- **License & Supply-Chain Risk:** **Low** — 100% Custom Kernel & Bootloader With Zero External C Libraries Or Submodules.
- **Portability / Reproducibility Risk:** **Medium** — Unchecked `sgdisk`/`python3` Dependencies Plus Strict PCI Device ID Allowlists (`0x100E`/`0x10D3` & AHCI) Cause Deterministic Fails When Host Packages Or VM Hardware Profiles Differ From Documented Defaults.
