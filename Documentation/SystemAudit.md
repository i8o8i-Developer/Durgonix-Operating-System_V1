# DOS V1 System-Wide Repository Audit

## Executive Summary

**DOS — Durgonix Operating System V1** Successfully Boots A Custom Freestanding `x86_64` Kernel From A Custom PE32+ UEFI Bootloader (`BOOTX64.EFI`), Passes Deterministic Boot-Time Self-Tests, And Launches Both A Ring-3 Graphical Desktop (`Desktop.elf`) And Interactive Shell (`Shell.elf`) Under QEMU `q35` + OVMF.

However, Transitioning From Feature Milestones (**0–13**) To **V1.0.0 Release Readiness** Exposes Critical Stabilization, Security, Concurrency, And Testing Gaps Documented Across This Phase 2 Audit Suite. Most Notably, Several Subsystems Operate In Single-Core Cooperative Or Polling Modes Despite Header Abstractions Implying Preemption Or Isolation (`Spinlock.h` Unused By Core Allocators, `scheduler_on_timer_tick()` Unwired From `PitTimer.c`, And Authentication Enforced Solely In Ring-3 UI).

---

## 1. Repository Inventory & Source Metrics

Total Tracked Source Code Across `Boot/`, `Kernel/`, `Tools/`, `Scripts/`, And `Userland/` Measures **18,238 Lines** Across **121 Files** (`wc -l`, Excludes Build Artifacts And Markdown Documentation).

| Subsystem Directory | Files | Source Lines | Primary Responsibilities |
|---|---:|---:|---|
| `Boot/` | 3 | 906 | Custom PE32+ UEFI Bootloader (`UefiBoot.c`, `BootJump.asm`, `UefiSpec.h`) |
| `Kernel/Architecture/` | 18 | 1,377 | `x86_64` Entry, GDT/TSS, IDT, PIC, CPUID, Exception Dispatch, ASM Context/Syscall Stubs |
| `Kernel/Core/` | 3 | 399 | `kernel_main()`, Freestanding Memory/String Runtime, `KERNEL_PANIC()` |
| `Kernel/MemoryManagement/` | 6 | 1,727 | Physical Bitmap Frame Allocator, 4-Level Paging VMM, Coalescing Kernel Heap, Boot Self-Tests |
| `Kernel/ProcessManagement/` | 6 | 1,662 | `ELF64` Loader, Kernel Thread Scheduler, `SYSCALL`/`SYSRET` Dispatcher, Synchronous User Process Runner |
| `Kernel/Drivers/` | 15 | 2,910 | PCI, Serial, PIT, RTC, PS/2 Keyboard & Mouse (`VMMouse`), Linear Framebuffer, `BootConsole`, AHCI SATA, `E1000`/`E1000E` |
| `Kernel/FileSystem/` | 3 | 1,844 | VFS Abstraction, Durgonix File System (`DFS V1`), Boot Self-Tests |
| `Kernel/Network/` | 8 | 1,373 | Ethernet, ARP, IPv4, ICMP, UDP, TCP, DNS Client, PID-Owned Socket Layer |
| `Kernel/Include/` | 46 | 1,460 | Kernel Internal Public Contracts, Hardware Formats, And UAPI Syscall Types |
| `Tools/` | 1 | 269 | Host-Side `MakeDfsImage.c` Pre-Populated Disk Generator |
| `Scripts/` | 5 | 455 | Build, Run, GDB Debug, Disk Installer (`InstallDOS.sh`), And QEMU Harness (`TestShellQEMU.sh`) |
| `Userland/` | 12 | 3,806 | `Crt0.asm`, User Runtime, `DosGfx`, `Desktop.elf`, `Shell.elf`, And Test ELFs (`Desktop.c` = 2,380+ Lines) |

### Build Artifact Inventory (`Build/`)

- **Active Outputs:** `BOOTX64.EFI` (`14,459 B`), `Kernel.elf` (`352,960 B` Unstripped; `text=117,540 B`, `data=72 B`, `bss=76,368 B`), `DOSV1.iso` (`9,138,176 B`), `EfiBoot.img` (`8,388,608 B`), `TestDisk.img` (`16,777,216 B`), `TestDisk.vdi` (`1,049,600 B`, VirtualBox Conversion), `MakeDfsImage` (`16,840 B`), `HelloUser.elf` (`21,008 B`), `FaultUser.elf` (`20,728 B`), `NetTest.elf` (`22,568 B`), `Shell.elf` (`31,024 B`), `Desktop.elf` (`116,568 B`, `.bss=442,976 B`).
- **Stale Unreferenced Build Artifacts Observed:** `Build/UserHello.elf` And `Build/UserFault.elf` Remain In `Build/` Alongside Current `HelloUser.elf` / `FaultUser.elf` (`make clean` Only Removes `HelloUser.elf` / `FaultUser.elf` Per `Makefile:442`). `DOSBootableDisk.img` Is Built By `make all` (`Makefile:135`) Rather Than `make test`.

---

## 2. Incomplete Implementations & Stubs

| Area | File & Symbol | Observed Limitation / Gap |
|---|---|---|
| Preemptive Timer Callback | `Kernel/ProcessManagement/Scheduler.c:167` / `PitTimer.c:19,85` | `scheduler_on_timer_tick()` Exists, Yet `timer_set_tick_callback()` Is Never Called; Preemption Is Inactive |
| User Process Scheduling | `Kernel/ProcessManagement/UserProcess.c:62` / `Scheduler.h:37` | `KernelProcess` Unused Outside `g_kernel_process`; Ring-3 Processes Block Synchronously In `SYS_EXEC`; `ContextSwitch.asm` Does Not Switch `CR3` |
| CPU Hardening | `Kernel/Architecture/X86_64/CPU/Cpuid.c:112-113` | Detects `has_smep` And `has_smap`, But `CR4` Is Never Written (`cpu_write_cr4()` Does Not Exist) |
| Interrupt Vectors & APIC | `Kernel/Architecture/X86_64/Interrupts/Idt.c:50-67` | Legacy 8259 PIC Only (`IRQs 0..15`); Vectors `48..255` Trigger Unhandled Halt; No `LAPIC` / `IOAPIC` / `SMP` |
| TCP Protocol Engine | `Kernel/Network/Tcp.c:20-26, 110-321` | Client-Only (`CLOSED`, `SYN_SENT`, `ESTABLISHED`, `FIN_WAIT`, `PEER_CLOSED`); No `LISTEN`, No Retransmit Timer, No Congestion Control |
| `DFS V1` Feature Gaps | `Kernel/FileSystem/DfsFileSystem.c:724, 1121` | `dfs_truncate_file_op()` Rejects `new_size != 0`; `permissions` Stored In Inode Never Checked; `dfs_format()` Unused |
| Userland Memory & FS APIs | `Kernel/Include/Syscall.h:12-35` | No Dynamic Heap (`sbrk`/`mmap`), No File Create/Write/Remove Syscalls Exposed To Ring 3, No `argv`/`envp` |
| `BootJump.asm` Stub | `Boot/Uefi/BootJump.asm:27-28` | `___chkstk_ms` Is A Bare `ret` Stub For PE32+ GCC Linkage |
| Hardware Drivers | `AhciStorage.c`, `E1000Net.c`, `Serial.c`, `RtcClock.c` | Polling-Only AHCI/E1000/RTC; Single Port (`ahci0`), Single NIC (`NetDevice.c` Ignores 2nd NIC), Single `COM1` |
| Desktop UI Ergonomics | `Userland/Desktop/Desktop.c:20, 1197` | File Explorer Caps Listing At `EXP_MAX_ENTRIES = 10` / 8 Rows With No Scrolling; Undocumented `tty-shell` Exit Command (`L845`) |

---

## 3. Temporary Workarounds & Hardcoded Assumptions

1. **Unconditional Destructive Boot Self-Tests (`Kernel/Core/KernelMain.c:136-179`):**
   - `pmm_run_self_tests()` Exhausts And Frees All Free Frames On Every Boot.
   - `DriversTest.c:73-87` Writes Test Data To **LBA 1..2** Of `ahci0` On Every Boot — Unsafe If The Primary AHCI Disk Uses A GPT Partition Table.
   - `FileSystemTest.c:82-166` Remounts Root `RW` And Creates/Writes `/User/Large.bin` And `/User/Persist.txt` On Every Boot Before Remounting `RO`.
2. **Hardcoded Network Topology (`Kernel/Network/Ipv4.c:44-51`):**
   - Static QEMU SLIRP Config (`10.0.2.15/24`, Gateway `10.0.2.2`, DNS `10.0.2.3:53`); No DHCP Client.
3. **Promiscuous NIC Mode (`Kernel/Drivers/Network/E1000Net.c:395`):**
   - Sets `E1000_RCTL_UPE | E1000_RCTL_MPE`, Accepting All Unicast And Multicast Ethernet Frames.
4. **Hardcoded Static `BootConsole` & `Userland` Limits:**
   - `ElfLoader.h:10` Caps User ELF Total Image + BSS At `256` Frames (`1 MiB`); `UserProcess.c:16` Caps Binary At `512 KiB`.
   - `MakeDfsImage.c:66-70` Only Uses `dir->direct_blocks[0]`, Hard-Capping Pre-Populated Directories At `64` Entries.
   - `Userland/Desktop/Desktop.c:1936-1961` Hardcodes Plaintext Credentials (`admin` / `dos`, `user` / `dos`, `guest`) And Displays Hints On Screen.

---

## 4. Documentation Drift & Naming Audit Summary

Three Documentation Drift Defects Were Verified Against Code:

| Document | Drift Observed | Ground Truth In Code |
|---|---|---|
| [`Documentation/HardwareSupportMatrix.md`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Documentation/HardwareSupportMatrix.md) (`L9`) | States `OVMF UEFI (BOOTX64.EFI -> Limine 9.6.7)` | Limine Completely Replaced By Custom PE32+ [`Boot/Uefi/UefiBoot.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Boot/Uefi/UefiBoot.c) In Milestone 13 |
| [`Documentation/BootAndInstallation.md`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Documentation/BootAndInstallation.md) (`L13`) | Describes ESP Partition As `16 MiB FAT32 ESP` | [`Scripts/InstallDOS.sh`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Scripts/InstallDOS.sh) (`L95`) Formats `FAT16`; [`Makefile`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Makefile) (`L216`) Formats `EfiBoot.img` As `FAT12` |
| [`Documentation/DevelopmentEnvironment.md`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Documentation/DevelopmentEnvironment.md) (`L58`) & [`Makefile`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Makefile) (`L155`) | Apt Hints List `mtools dosfstools`, Omit `gdisk` And `python3` | `InstallDOS.sh` Requires `sgdisk` (`gdisk`), And `TestShellQEMU.sh` Requires `python3` |

---

## 5. High-Level Release Verdict

**Current Status: `NOT READY FOR V1.0.0 RELEASE` (Phase 2 Stabilization Required).**

Five Must-Fix P0 Blockers Separate Current Milestone 13 From Production V1.0.0 Readiness:
1. Fix `SYS_FS_LIST` Out-Of-Bounds Kernel/User Buffer Write (`Syscall.c:342` / `DfsFileSystem.c:1105-1111`).
2. Enforce W^X And Bounds Validation In `UefiBoot.c` And `ElfLoader.c` (`PT_LOAD` Overlaps, `p_filesz <= p_memsz`, Stack Guard Reservation, Kernel `.text`/`.rodata`/`.data` Protection).
3. Enforce Concurrency Safety (`Spinlock.h` Across Allocators, VFS, Network, And Drivers) Or Document Strict UP Constraints While Disabling Preemption Intentionally.
4. Separate Destructive Boot Self-Tests (`DriversTest.c` LBA 1..2, `FileSystemTest.c` `/User` Mutation) From Normal OS Boot Under `#ifdef DOS_RUN_BOOT_SELF_TESTS`.
5. Harden `SYS_EXEC` Stack Depth Limit, `framebuffer_map_for_user` Upper Bound, `UDP` Queue Bounds, And `MakeDfsImage.c` Filename Length Bounds.
