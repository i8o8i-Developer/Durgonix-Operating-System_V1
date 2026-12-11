# DOS — Durgonix Operating System V1

An Independently Designed 64-Bit Monolithic Operating System Kernel For The `x86_64` Architecture, Built Incrementally In C And `x86_64` Assembly.

## Project Goals

- Own The Full Operating System Software Stack From First Principles: Bootloader, Kernel, Memory Manager, Scheduler, Device Drivers, Virtual Filesystem, System Call Interface, And User Space.
- Build In Small, Reproducible, Verified Milestones Under QEMU And GDB.
- Maintain Strict Freestanding C Code With Zero Dependence On Host C Runtimes Or External Kernels.

## Current Status

- **Milestone 0 — Environment Verification:** Completed And Verified. Host And WSL2 (`Ubuntu 24.04.4 LTS`) Toolchain Inspected, Documented, And Verified With Freestanding Compilation.
- **Milestone 1 — Bootable Kernel Skeleton:** Completed And Verified. Higher-Half `x86_64` Kernel Compiles Cleanly Without Warnings, Boots Under QEMU + OVMF UEFI Via Limine `9.6.7`, Outputs The Verified DOS V1 Banner Over COM1 Serial, And Supports GDB Breakpoints At `kernel_entry` And `kernel_main`.
- **Milestone 2 — CPU And Architecture Foundations:** Completed And Verified. Kernel-Owned 64-Bit GDT (`0x08`/`0x10`/`0x18`/`0x20`/`0x28` TSS With `IST1` Double-Fault Stack), `256`-Entry IDT With Uniform Assembly Stubs, CPUID Feature Detection, And Exception Register-Dump Diagnostics Verified In QEMU (Including Deliberate `#UD` Fault Injection).
- **Milestone 3 — Physical Memory Management:** Completed And Verified. Full Bootloader Memory Map Parsing, Kernel/Bootloader/Firmware/Framebuffer Reservation, `4 KiB` Physical Page Frame Bitmap Allocator, And Full Exhaustion/Boundary Self-Tests Verified In QEMU (`53271` Free Frames Tested And Released With Zero Leaks).
- **Milestone 4 — Virtual Memory:** Completed And Verified. `x86_64` 4-Level Paging Abstractions, Canonical Address Validation, `IA32_EFER.NXE` And `CR0.WP` Enforcement, Page Map/Unmap/Protect/Translate Operations, Higher-Half Shared `CR3` Address-Space Switching, And Readable `#PF` Diagnostics Verified In QEMU (`make test`, `make test-pagefault`, And `make test-exception`).
- **Milestone 5 — Kernel Heap And Core Runtime:** Completed And Verified. Expanded Freestanding String/Memory Utilities And Implemented A VMM-Backed Higher-Half Coalescing Kernel Heap (`0xFFFFC00000000000`, `16`-Byte Aligned, Magic-Guarded Invalid/Double-Free Detection, Dynamic Page Expansion, And Defined OOM Rollback) Verified In QEMU.
- **Milestone 6 — Timer And Scheduling:** Completed And Verified. Dual `8259` PIC Remapping (`32..47`), `100 Hz` PIT Monotonic Timer, `KernelThread` / `KernelProcess` Structures, `x86_64` Assembly Context Switch (`ContextSwitch.asm`), Preemptive Round-Robin Scheduler (`20 ms` Quantum + `scheduler_yield()`), And IRQ-Safe `Spinlock` Verified Across Concurrent Threads In QEMU.
- **Milestone 7 — Basic Device Drivers:** Completed And Verified. Defined Driver Registry With Failure Reporting, Formalized Serial (`COM1`) And Timer (`PIT`) Drivers, Implemented `i8042` PS/2 Keyboard (`IRQ1`, Scancode Set `1`), PCI Bus Enumeration (`0xCF8`/`0xCFC`), And Q35 `AHCI` SATA DMA Block Driver (`BlockDevice`) Verified Against A Disposable `16 MiB` Disk Image In QEMU.
- **Milestone 8 — Storage And Filesystem (`DFS V1`):** Completed And Verified. Implemented Filesystem-Agnostic VFS Layer (`Vfs.c`) And Custom From-Scratch **Durgonix File System (`DFS V1`)** (`4 KiB` Blocks, Checksummed Superblock, Allocation Bitmap, `128`-Byte Inodes With Direct + Single-Indirect Addressing, `64`-Byte Directory Entries, And Host `Tools/MakeDfsImage.c`), Verified Read-Only First And Then Full Read-Write + `70000`-Byte Indirect I/O + Remount Persistence In QEMU.
- **Milestone 9 — User Mode And System Calls:** Completed And Verified. Configured `SYSCALL`/`SYSRET` MSR Boundary (`IA32_STAR`, `IA32_LSTAR`, `IA32_FMASK`, `IA32_EFER.SCE`), `TSS.RSP0` Stack Transitions, Page-Validated System Call ABI V1 (`SYS_ABI_VERSION`, `SYS_GETPID`, `SYS_WRITE`, `SYS_EXIT`), `ELF64` `PT_LOAD` User Loader (`UserProcess.c`, `ElfLoader.c`), And Ring 3 Fault Containment Verified With `/System/HelloUser.elf` And `/System/FaultUser.elf` In QEMU.
- **Milestone 10 — User-Space Runtime And Shell:** Completed And Verified. Built Freestanding Ring 3 User-Space C Runtime (`Userland/Runtime/Crt0.asm`, `DosUserRuntime.c`), Expanded System Call ABI V1 (`SYS_READ`, `SYS_MEMINFO`, `SYS_REBOOT`, `SYS_EXEC`, `SYS_FS_LIST`, `SYS_FS_READ`), Enabled `IRQ4` COM1 RX Ring Buffering + Nested `UserProcess` Support, And Implemented User-Space Interactive Shell (`/System/Shell.elf`) With Built-In Commands (`help`, `clear`, `meminfo`, `ls`, `cat`, `run`, `pid`, `echo`, `reboot`, `exit`) And Child Fault Recovery Verified In QEMU (`make test` + `make test-reboot`).
- **Milestone 11 — Networking And Advanced Drivers:** Completed And Verified. Implemented Abstract `NetDevice`, Intel `82540EM`/`82574L` NIC Driver (`E1000Net.c`), `MC146818` CMOS RTC Driver (`RtcClock.c`), Layered Protocol Stack (`Ethernet`, `ARP`, `IPv4`/`ICMP`, `UDP`, `TCP`, `DNS`, And `Socket` Handles), Networking Syscalls (`SYS_NET_*`, `SYS_RTC_TIME`), Shell Commands (`netinfo`, `ping`, `rtc`), And Ring 3 Packet Exchange (`/System/NetTest.elf`) Verified Across Controlled QEMU SLIRP Network.
- **Milestone 12 — Graphics And Desktop:** Completed And Verified. Implemented Kernel `Linear Framebuffer` Mapping (`Framebuffer.c`), `i8042` `IRQ12` PS/2 Mouse (`Ps2Mouse.c`), Unified `DosInputEvent` Stream (`InputEvent.c`), Minimal Graphics/Input Syscalls (`SYS_GFX_INFO`, `SYS_GFX_MAP`, `SYS_INPUT_POLL`), User-Space `32`-BPP Drawing + `8x8` Font (`DosGfx.c`, `DosFont8x8.h`), And User-Space Window Manager / GUI Toolkit / Desktop Utilities (`/System/Desktop.elf` Launched Via `desktop`), Verified For Pixel Output And Input Event Routing In QEMU.
- **Milestone 13 — Custom Bootloader And Installation:** Completed And Verified. Built Freestanding Self-Hosted PE32+ UEFI Bootloader (`Boot/Uefi/UefiBoot.c` + `Boot/Uefi/BootJump.asm` -> `BOOTX64.EFI`), Replaced Limine With Versioned **DOS Boot Protocol V1** (`DosBootAdapter.c` + `BootInfo.h` Magic/Version Validation), Implemented `\boot\Kernel.bak` Recovery & Missing-Kernel Diagnostics, Added Safe Disk Installer (`Scripts/InstallDOS.sh`) Generating GPT Bootable Disk (`Build/DOSBootableDisk.img`) + Self-Hosted ISO (`Build/DOSV1.iso`), And Verified All Suites In QEMU (`make test`, `make test-boot-fail`, `make test-disk-boot`, `make test-reboot`, `make test-pagefault`, `make test-exception`).

## Prerequisites (Ubuntu 24.04 WSL2)

Install The Required Build, Emulator, And Debugging Tools Inside WSL2:

```bash
sudo apt update && sudo apt install -y build-essential nasm qemu-system-x86 gdb xorriso mtools dosfstools ovmf
```

See [DevelopmentEnvironment.md](Documentation/DevelopmentEnvironment.md) For Exact Detected Versions And Verification Steps.

## Build, Run, And Debug Commands

Run All Build And Emulator Commands From Inside The `DOS/` Directory Within WSL2 (`Ubuntu-24.04`):

```bash
make clean          # Remove Build Artifacts
make                # Build Custom BOOTX64.EFI, Kernel.elf, DOSV1.iso, And DOSBootableDisk.img
make bootloader     # Build Only The Custom PE32+ UEFI Bootloader (Build/BOOTX64.EFI)
make kernel         # Build Only The Freestanding Kernel ELF (Build/Kernel.elf)
make boot-disk      # Build Bootable GPT Disk Image (Build/DOSBootableDisk.img)
make run            # Boot Build/DOSV1.iso In QEMU (UEFI + Serial Stdio)
make run-gui        # Boot Build/DOSV1.iso In QEMU GTK Display Window (Boot Log -> Splash -> Desktop)
make debug          # Boot QEMU Paused With GDB Server On localhost:1234
make test           # Run Full Self-Hosted UEFI Boot, Shell, Networking, And Desktop Verification
make test-boot-fail # Verify Bootloader Recoverable Diagnostic On Missing Kernel Image
make test-disk-boot # Verify Direct GPT Bootable Disk Image Boot Under OVMF
make test-reboot    # Verify User-Space Shell 'reboot' System Call Reset In QEMU
make test-exception # Run Deliberate #UD Fault-Injection Test In QEMU
make test-pagefault # Run Deliberate #PF Page-Fault Diagnostic Test In QEMU
```

## Documentation Index

- [Roadmap.md](Roadmap.md) — Milestone Plan, Progress, And Next Tasks
- [Architecture.md](Architecture.md) — High-Level System Architecture
- [Contributing.md](Contributing.md) — Repository Conventions And Coding Standards
- [Documentation/DevelopmentEnvironment.md](Documentation/DevelopmentEnvironment.md) — Toolchain Setup And Verification
- [Documentation/BootFlow.md](Documentation/BootFlow.md) — Firmware, Bootloader, And Kernel Entry Flow
- [Documentation/MemoryMap.md](Documentation/MemoryMap.md) — Physical And Virtual Memory Layout
- [Documentation/Debugging.md](Documentation/Debugging.md) — QEMU And GDB Debugging Workflow
- [Documentation/CpuAndInterrupts.md](Documentation/CpuAndInterrupts.md) — `x86_64` Boot State, GDT/TSS, IDT, And Exception Diagnostic Path
- [Documentation/VirtualMemory.md](Documentation/VirtualMemory.md) — `x86_64` 4-Level Paging, Canonical Addresses, And `#PF` Diagnostics
- [Documentation/KernelHeap.md](Documentation/KernelHeap.md) — Kernel Heap Virtual Layout, Alignment, And Safety Rules
- [Documentation/TimerAndScheduling.md](Documentation/TimerAndScheduling.md) — `8259` PIC, `100 Hz` PIT Timer, Context Switching, And Scheduler Design
- [Documentation/DeviceDrivers.md](Documentation/DeviceDrivers.md) — Device Driver Model, Register Interfaces, And QEMU `q35` Hardware Scope
- [Documentation/DurgonixFileSystem.md](Documentation/DurgonixFileSystem.md) — Custom Durgonix File System (`DFS V1`) On-Disk Specification And VFS Integration
- [Documentation/UserModeAndSyscalls.md](Documentation/UserModeAndSyscalls.md) — Ring 3 Boundary, `SYSCALL`/`SYSRET` ABI V1, Pointer Validation, And `ELF64` Process Isolation
- [Documentation/UserRuntimeAndShell.md](Documentation/UserRuntimeAndShell.md) — User-Space C Runtime, Startup/Exit Contract, Interactive Shell Commands, And Fault Recovery
- [Documentation/NetworkingArchitecture.md](Documentation/NetworkingArchitecture.md) — `NetDevice`, `E1000`/`E1000E`, Layered IPv4/UDP/TCP/DNS Stack, And Socket Syscalls
- [Documentation/HardwareSupportMatrix.md](Documentation/HardwareSupportMatrix.md) — Supported QEMU `q35` Hardware Baseline And Explicit Non-Claims Matrix
- [Documentation/GraphicsAndDesktop.md](Documentation/GraphicsAndDesktop.md) — Linear Framebuffer Mapping, Unified Input Events, And User-Space Desktop Architecture
- [Documentation/BootAndInstallation.md](Documentation/BootAndInstallation.md) — Bootable Images, Recovery Workflow, Safe Disk Installer, And Hardware Scope
- [Documentation/Decisions/0001-InitialBootStrategy.md](Documentation/Decisions/0001-InitialBootStrategy.md) — Initial Bootloader Architecture Decision Record
- [Documentation/Decisions/0002-GdtAndIdtModel.md](Documentation/Decisions/0002-GdtAndIdtModel.md) — Kernel GDT, TSS, And IDT Exception Model Decision Record
- [Documentation/Decisions/0003-PhysicalMemoryAllocator.md](Documentation/Decisions/0003-PhysicalMemoryAllocator.md) — Physical Page Frame Bitmap Allocator Decision Record
- [Documentation/Decisions/0004-VirtualMemoryPolicy.md](Documentation/Decisions/0004-VirtualMemoryPolicy.md) — Virtual Memory Mapping Policy And Address-Space Decision Record
- [Documentation/Decisions/0005-KernelHeapAllocator.md](Documentation/Decisions/0005-KernelHeapAllocator.md) — Coalescing Block Kernel Heap Allocator Decision Record
- [Documentation/Decisions/0006-SchedulerAndTimerModel.md](Documentation/Decisions/0006-SchedulerAndTimerModel.md) — Preemptive Round-Robin Scheduler And PIC/PIT Timer Decision Record
- [Documentation/Decisions/0007-DeviceDriverModel.md](Documentation/Decisions/0007-DeviceDriverModel.md) — Device Driver Registry And Q35 AHCI Block Model Decision Record
- [Documentation/Decisions/0008-VfsAndDfsV1.md](Documentation/Decisions/0008-VfsAndDfsV1.md) — Virtual Filesystem And Custom Durgonix File System (`DFS V1`) Decision Record
- [Documentation/Decisions/0009-SyscallAbiAndElfModel.md](Documentation/Decisions/0009-SyscallAbiAndElfModel.md) — `SYSCALL`/`SYSRET` ABI V1 And `ELF64` User Process Decision Record
- [Documentation/Decisions/0010-UserRuntimeAndShellModel.md](Documentation/Decisions/0010-UserRuntimeAndShellModel.md) — User-Space C Runtime, Nested `SYS_EXEC`, And Ring 3 Interactive Shell Decision Record
- [Documentation/Decisions/0011-NetworkStackAndDriverMatrix.md](Documentation/Decisions/0011-NetworkStackAndDriverMatrix.md) — Intel `E1000`/`E1000E` NIC, Protocol Stack, And Hardware Support Matrix Decision Record
- [Documentation/Decisions/0012-FramebufferAndUserDesktop.md](Documentation/Decisions/0012-FramebufferAndUserDesktop.md) — Linear Framebuffer Mapping, Unified Input, And User-Space Desktop Decision Record
- [Documentation/Decisions/0013-CustomUefiBootProtocol.md](Documentation/Decisions/0013-CustomUefiBootProtocol.md) — Custom PE32+ UEFI Bootloader And DOS Boot Protocol V1 Decision Record

### Phase 2 Stabilization & Audit Documentation

- [Documentation/SystemAudit.md](Documentation/SystemAudit.md) — Complete Repository Inspection, Module Map, Workarounds, And Convention Review
- [Documentation/ArchitectureAudit.md](Documentation/ArchitectureAudit.md) — Subsystem Boundaries, Data Flows, And Architecture Conformance Review
- [Documentation/SecurityAudit.md](Documentation/SecurityAudit.md) — Privilege Boundaries, Syscall Validation, W^X, And Exploitation Surface Audit
- [Documentation/ReliabilityAudit.md](Documentation/ReliabilityAudit.md) — Concurrency, Spinlock Adoption, Filesystem Integrity, Exception, And Panic Analysis
- [Documentation/PerformanceReport.md](Documentation/PerformanceReport.md) — Boot Timing Profile, Artifact Footprint, Algorithmic Bottlenecks, And Instrumentation Status
- [Documentation/DependencyInventory.md](Documentation/DependencyInventory.md) — Runtime Independence, Toolchain Matrix, And Hardware/Firmware Contract Inventory
- [Documentation/TestingStrategy.md](Documentation/TestingStrategy.md) — Test Coverage Gaps, Unit/Security/Stress Suites, And Release Gate Criteria
- [Documentation/ReleaseReadiness.md](Documentation/ReleaseReadiness.md) — Consolidated `V1.0.0` Scorecard And Prioritized Stabilization Plan
