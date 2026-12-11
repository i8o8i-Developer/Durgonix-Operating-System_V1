<div align="center">

# DOS — Durgonix Operating System V1

**An Independently Engineered, Freestanding 64-Bit (`x86_64`) Operating System Built From First Principles In C11 & NASM Assembly**

[![Version](https://img.shields.io/badge/Version-V1.0.0-0ea5e9?style=for-the-badge)](Documentation/ReleaseReadiness.md)
[![Architecture](https://img.shields.io/badge/Architecture-x86__64%20UEFI-1e40af?style=for-the-badge)](Architecture.md)
[![Language](https://img.shields.io/badge/Language-C11%20%7C%20NASM%20x86__64-0f766e?style=for-the-badge)](Contributing.md)
[![Filesystem](https://img.shields.io/badge/Filesystem-DFS%20V1%20(Custom)-059669?style=for-the-badge)](Documentation/DurgonixFileSystem.md)
[![Tests](https://img.shields.io/badge/Test%20Suites-10%2F10%20Passing-16a34a?style=for-the-badge)](Documentation/TestingStrategy.md)
[![License](https://img.shields.io/github/license/i8o8i-Developer/Durgonix-Operating-System_V1?style=for-the-badge&color=2563eb)](LICENSE)

[![Last Commit](https://img.shields.io/github/last-commit/i8o8i-Developer/Durgonix-Operating-System_V1?style=flat-square&color=38bdf8)](https://github.com/i8o8i-Developer/Durgonix-Operating-System_V1/commits/main)
[![Repo Size](https://img.shields.io/github/repo-size/i8o8i-Developer/Durgonix-Operating-System_V1?style=flat-square&color=2dd4bf)](https://github.com/i8o8i-Developer/Durgonix-Operating-System_V1)
[![Boot Protocol](https://img.shields.io/badge/Bootloader-Custom%20PE32%2B%20UEFI%20(No%20Limine)-10b981?style=flat-square)](Documentation/BootFlow.md)
[![Compiler Flags](https://img.shields.io/badge/Build-Warning--Free%20(--Werror)-dc2626?style=flat-square)](Makefile)

</div>

---

## Overview

**DOS (Durgonix Operating System V1)** Is A Complete, Standalone 64-Bit Operating System Written From Scratch With Zero Reliance On External Kernels, Standard C Libraries, Or Third-Party Bootloaders. Every Layer Of The Software Stack—From Raw PE32+ UEFI Boot Services Handoff And 4-Level Higher-Half Paging To A Custom On-Disk Filesystem (`DFS V1`), TCP/IP Networking Stack, Ring-3 `SYSCALL`/`SYSRET` Sandbox, And Flicker-Free Composited Desktop Environment—Is Owned, Instrumented, And Verified End-To-End Under QEMU (`q35`) And VirtualBox.

### Design Principles

- **Zero External Runtime Dependencies:** Pure Freestanding C11 (`-ffreestanding -nostdlib`) And `x86_64` NASM Assembly Compiled Cleanly With `-Wall -Wextra -Werror -Wshadow -Wconversion`.
- **Self-Hosted Boot Chain:** Custom PE32+ `BOOTX64.EFI` Bootloader Implementing **DOS Boot Protocol V1**, Automatic `\boot\Kernel.bak` Failover Recovery, And Direct GPT Boot Disk Image Creation.
- **Strong Privilege Isolation:** Higher-Half Monolithic Kernel (`0xFFFFFFFF80000000`) Separated From Ring-3 `ELF64` User Processes With Hardware `W^X` / `NXE` / `CR0.WP` Enforcement, Stack Guard Windows, Pointer-Validated Syscalls, And Safe Fault Containment.
- **Reproducible Verification Gate:** Automated Host Unit Testing (`ASan`/`UBSan`), Ring-3 Security Probes, `RDTSC` Micro-Benchmarks, Stress Suites, Disk/Failure Boot Checks, And Fault-Injection Regression Suites (`10/10` Passing Via `make test-all`).

---

## System Highlights & Capabilities

| Subsystem | Implemented Architecture & Key Features | Reference |
| :--- | :--- | :--- |
| **UEFI Bootloader** | Custom PE32+ `BOOTX64.EFI` (`x86_64` MS ABI), 4-Level HHDM + Higher-Half Mapping, Per-Segment `W^X`, GOP Framebuffer Handoff, `\boot\Kernel.bak` Backup Recovery | [BootFlow.md](Documentation/BootFlow.md) |
| **CPU & Interrupts** | 64-Bit GDT/TSS (`IST1` Double-Fault Stack), `256`-Entry IDT, `8259` PIC Remapping (`IRQ0..15` -> Vectors `32..47`), `CPUID` Inspection, Full Register & `#PF` `CR2` Diagnostics | [CpuAndInterrupts.md](Documentation/CpuAndInterrupts.md) |
| **Memory Management** | `4 KiB` PMM Bitmap Allocator With `O(1)` Permanent-Reservation Snapshot, Canonical 4-Level VMM (`NXE` + `CR0.WP`), Higher-Half `16 MiB` Coalescing `KernelHeap` (`0xFFFFC00000000000`) | [VirtualMemory.md](Documentation/VirtualMemory.md) |
| **Scheduling & Concurrency** | `100 Hz` `8254` PIT Monotonic Tick, `20 ms` Preemptive Round-Robin `Scheduler`, `x86_64` Assembly Context Switch, IRQ-Safe `Spinlock` Primitives Across Allocators, VFS, And Queues | [TimerAndScheduling.md](Documentation/TimerAndScheduling.md) |
| **Custom Filesystem (`DFS V1`)** | From-Scratch VFS + `DFS V1` (`4 KiB` Blocks, Checksummed Superblock, Bitmap Allocator, `128`-Byte Inodes With Direct + Indirect Blocks, `64`-Byte Directory Entries, Host `MakeDfsImage` Tool) | [DurgonixFileSystem.md](Documentation/DurgonixFileSystem.md) |
| **Drivers & Hardware** | Driver Registry Covering `COM1` UART (`115200` + `IRQ4` RX Ring), `i8042` PS/2 Keyboard (`IRQ1`) & Mouse (`IRQ12`), PCI Mechanism #1, `AHCI` SATA DMA, `MC146818` RTC, Linear Framebuffer | [DeviceDrivers.md](Documentation/DeviceDrivers.md) |
| **Networking Stack** | Intel `E1000`/`E1000E` (`82540EM`/`82574L`) MMIO DMA Driver + `Ethernet`, `ARP`, `IPv4`/`ICMP`, `UDP`, `TCP`, `DNS`, And Socket Handles Exposed To Ring 3 | [NetworkingArchitecture.md](Documentation/NetworkingArchitecture.md) |
| **User Mode & Syscalls** | Fast `SYSCALL`/`SYSRET` ABI V1 (`24` Syscalls `SYS_ABI_VERSION..SYS_POWEROFF`), `ELF64` `PT_LOAD` Loader With Guard Page & `W^X`, Bounded `SYS_EXEC` Recursion (`<= 6`), `Shell.elf` CLI | [UserModeAndSyscalls.md](Documentation/UserModeAndSyscalls.md) |
| **Desktop & Boot Experience** | Scrolling Boot Console (`ConsoleFont8x8`), 5-Second Wall-Clock Boot Splash Animation, Multi-User Sign-In/Logout/Reboot/Power Off, Double-Buffered RAM Compositor With 64-Bit Dirty-Rect Blitting & Mouse-Move Coalescing | [GraphicsAndDesktop.md](Documentation/GraphicsAndDesktop.md) |

### Built-In Desktop Applications (`Userland/Desktop/`)

- **DOS Terminal:** Interactive In-Desktop Ring-3 Command Shell (`help`, `ls`, `cat`, `cd`, `run <elf>`, `meminfo`, `netinfo`, `ping`, `rtc`, `logout`, `reboot`, `tty-shell`).
- **System Monitor:** Live `~1s` Hardware Telemetry Dashboard Tracking Physical RAM Utilization, Kernel Heap Graph History, Uptime, And NIC TX/RX Packet Counters.
- **File Explorer:** Graphical `DFS V1` Browser With Places Sidebar (`/`, `/System`, `/User`), Back/Up Navigation, File Preview Inspector, And Double-Click `ELF64` Execution.
- **Network Center:** Live NIC Link Telemetry, Gateway `ICMP` Ping Runner, And In-Desktop `/System/NetTest.elf` Verification Launcher.

---

## Repository Layout

```text
DOS/
├── Boot/Uefi/                  # Self-Hosted PE32+ UEFI Bootloader (UefiBoot.c, BootJump.asm, UefiSpec.h)
├── Kernel/
│   ├── Architecture/X86_64/    # Entry, GDT/TSS, IDT, Interrupt Stubs, ContextSwitch, SYSCALL, CPUID
│   ├── Core/                   # KernelMain, Panic, FreestandingRuntime
│   ├── Drivers/                # Serial, PitTimer, RtcClock, Ps2Keyboard, Ps2Mouse, PCI, AHCI, E1000, Framebuffer, BootConsole
│   ├── FileSystem/             # Filesystem-Agnostic VFS & Custom Durgonix File System (DFS V1)
│   ├── Include/                # Kernel Headers, BootInfo, Syscall ABI, DfsFormat, Spinlock
│   ├── MemoryManagement/       # PhysicalMemoryManager, VirtualMemoryManager, KernelHeap
│   ├── Network/                # Ethernet, ARP, IPv4, ICMP, UDP, TCP, DNS, Socket
│   └── ProcessManagement/      # Scheduler, ElfLoader, UserProcess, Syscall Dispatch
├── Userland/
│   ├── Desktop/                # Desktop, WindowManager, LoginScreen, TerminalApp, FileExplorerApp, SysMonitorApp
│   ├── Graphics/               # DosGfx (RAM Backbuffer + 64-Bit Dirty-Rect Blit) & DosFont8x8
│   ├── Runtime/                # Ring-3 Crt0.asm & DosUserRuntime Syscall Wrappers
│   ├── Shell/                  # Interactive Ring-3 Serial Shell (Shell.c)
│   └── Tests/                  # HelloUser, FaultUser, NetTest, SecurityTest, DepthBomb
├── Tools/                      # Host Tooling (MakeDfsImage.c)
├── Scripts/                    # Build, RunQEMU, DebugQEMU, InstallDOS, ConvertToVdi, RunAllTests
├── Tests/                      # Host Unit Tests (HostUnitTests.c With ASan & UBSan)
└── Documentation/              # Phase 2 Audit Reports, Architecture Docs, Hardware Matrix & ADRs (0001..0013)
```

---

## Prerequisites & Quick Start

### 1. Install Build & Emulator Dependencies (`Ubuntu 24.04 WSL2`)

```bash
sudo apt update && sudo apt install -y \
  build-essential nasm qemu-system-x86 qemu-utils \
  python3 gdisk gdb xorriso mtools dosfstools ovmf
```

Verify Tool Readiness From Inside `DOS/`:

```bash
make check-tools
```

### 2. Build ISO, Disk Images & VirtualBox VDI

```bash
make clean   # Remove Previous Build Artifacts
make         # Builds BOOTX64.EFI, Kernel.elf, Userland ELFs, DOSV1.iso, DOSBootableDisk.img & TestDisk.vdi
```

### 3. Boot In QEMU (`x86_64` `q35` + OVMF UEFI)

```bash
make run-gui # Launch Full Graphical Mode (Scrolling Boot Log -> 5s Boot Splash -> Login & Desktop)
make run     # Launch Headless Serial Console Mode
make debug   # Launch QEMU Paused For GDB Attachment On localhost:1234 (gdb -x .gdbinit Build/Kernel.elf)
```

### 4. Boot In Oracle VirtualBox

1. Create A **64-Bit (`Other / Unknown 64-bit`)** VM With **EFI Enabled (`System -> Motherboard -> Enable EFI`)** And `>= 256 MB` RAM.
2. Attach `Build/DOSV1.iso` As The Optical Drive And `Build/TestDisk.vdi` (Generated With Deterministic UUID `{bec8520b-9a0c-4006-abab-4de60a54b2bd}`) On An **AHCI SATA** Controller.
3. Configure **Network -> Adapter 1 -> Intel PRO/1000 MT Desktop (`82540EM`, NAT)** And **PS/2 Mouse / Keyboard** Under System Pointing Device.

---

## Automated Verification & Benchmarks

Run The Complete Release Gate Suite Inside `DOS/`:

```bash
make test-all
```

| Suite Target | What It Verifies | Latest Verified Status |
| :--- | :--- | :--- |
| `make test-unit` | Host `DFS V1` On-Disk Layout, Bounds & Integer-Overflow Unit Checks (`ASan` + `UBSan`) | **PASS** (2s) |
| `make test` | End-To-End Self-Hosted UEFI Boot, 5s Splash Marker, `PixelVerify=PASS`, GUI Terminal, Login & Shell Fault Recovery | **PASS** (83s) |
| `make test-security` | Ring-3 Canonical/Kernel Pointer Rejection, `W^X`, Bad-FD Hardening & `SYS_EXEC` Recursion Depth Cap (`6`) | **PASS** (13s) |
| `make test-stress` | Allocator Exhaustion, Scheduler Concurrency & Repeated `DFS V1` I/O Cycles | **PASS** (90s) |
| `make test-bench` | `RDTSC`-Calibrated Micro-Benchmarks (`PMM ~515 ns`, `Heap ~682 ns`, `VMM ~1419 ns`, `Yield ~322 ns`) | **PASS** (87s) |
| `make test-disk-boot` | Direct GPT Bootable Disk (`Build/DOSBootableDisk.img`) Handoff Under OVMF UEFI | **PASS** (12s) |
| `make test-boot-fail` | Recoverable Bootloader Diagnostic When Both `\boot\Kernel.elf` And `\boot\Kernel.bak` Are Missing | **PASS** (13s) |
| `make test-reboot` | Clean Platform Reset Triggered Via Ring-3 `SYS_REBOOT` Syscall | **PASS** (37s) |
| `make test-pagefault` | Deliberate `#PF` (`CR2 = 0x0000000060000000`) Diagnosis & Clean Halt Containment | **PASS** (43s) |
| `make test-exception` | Deliberate `#UD` (`Vector 6`) Full Register Snapshot & Halt Containment | **PASS** (42s) |

**Individual Build Targets:** `make bootloader`, `make kernel`, `make iso`, `make boot-disk`, `make vdi`.

---

## Documentation & Engineering Decisions

### Core Architecture & Specifications

- [Architecture.md](Architecture.md) — End-To-End Monolithic Kernel & Desktop Architecture
- [Roadmap.md](Roadmap.md) — Milestone Progression (M0–M13) & Post-V1 Scope
- [Contributing.md](Contributing.md) — Coding Standards, Naming Conventions & Freestanding Rules
- [Documentation/DevelopmentEnvironment.md](Documentation/DevelopmentEnvironment.md) — Toolchain Versions & WSL2 Setup
- [Documentation/HardwareSupportMatrix.md](Documentation/HardwareSupportMatrix.md) — Supported `q35` Hardware Baseline & Explicit Non-Claims
- [Documentation/BootAndInstallation.md](Documentation/BootAndInstallation.md) — Self-Hosted UEFI Installer, Recovery & VDI Conversion

### Subsystem Deep Dives

- [BootFlow.md](Documentation/BootFlow.md) | [MemoryMap.md](Documentation/MemoryMap.md) | [Debugging.md](Documentation/Debugging.md)
- [CpuAndInterrupts.md](Documentation/CpuAndInterrupts.md) | [VirtualMemory.md](Documentation/VirtualMemory.md) | [KernelHeap.md](Documentation/KernelHeap.md)
- [TimerAndScheduling.md](Documentation/TimerAndScheduling.md) | [DeviceDrivers.md](Documentation/DeviceDrivers.md) | [DurgonixFileSystem.md](Documentation/DurgonixFileSystem.md)
- [UserModeAndSyscalls.md](Documentation/UserModeAndSyscalls.md) | [UserRuntimeAndShell.md](Documentation/UserRuntimeAndShell.md)
- [NetworkingArchitecture.md](Documentation/NetworkingArchitecture.md) | [GraphicsAndDesktop.md](Documentation/GraphicsAndDesktop.md)

### Phase 2 Release Stabilization Audits

- [ReleaseReadiness.md](Documentation/ReleaseReadiness.md) — Consolidated `V1.0.0` Gate Scorecard
- [SystemAudit.md](Documentation/SystemAudit.md) | [ArchitectureAudit.md](Documentation/ArchitectureAudit.md) | [SecurityAudit.md](Documentation/SecurityAudit.md)
- [ReliabilityAudit.md](Documentation/ReliabilityAudit.md) | [PerformanceReport.md](Documentation/PerformanceReport.md) | [DependencyInventory.md](Documentation/DependencyInventory.md) | [TestingStrategy.md](Documentation/TestingStrategy.md)

### Architecture Decision Records (`0001–0013`)

`Documentation/Decisions/` Documents Every Core Milestone Choice From `0001-InitialBootStrategy.md` Through `0013-CustomUefiBootProtocol.md`.

---

## License

This Project Is Licensed Under The **MIT License** — See The [LICENSE](LICENSE) File For Full Details.
