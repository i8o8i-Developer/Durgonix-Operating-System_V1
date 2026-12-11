# DOS V1 Roadmap

This Document Tracks All Development Milestones For **DOS — Durgonix Operating System V1**. Each Milestone Must Compile Cleanly, Pass Reproducible QEMU Verification, And Update Documentation Before Advancing.

## Milestone Summary

| Milestone | Title | Status | Notes |
|---|---|---|---|
| 0 | Environment Verification | Completed | WSL2 `Ubuntu-24.04` Toolchain Installed, Verified, And Recorded In `Documentation/DevelopmentEnvironment.md` |
| 1 | Bootable Kernel Skeleton | Completed | Verified Clean Build (`Build/DOSV1.iso`), QEMU OVMF UEFI Serial Boot Banner, And GDB Breakpoints (`kernel_entry`, `kernel_main`) |
| 2 | CPU And Architecture Foundations | Completed | GDT, 64-Bit TSS (`IST1`), `256`-Entry IDT, CPUID Detection, And Exception Diagnostics Verified In QEMU (`make test` + `make test-exception`) |
| 3 | Physical Memory Management | Completed | Full Memory Map Parsing, Safe Region Reservation, `4 KiB` Frame Bitmap Allocator, And Boundary/Exhaustion Tests Verified In QEMU |
| 4 | Virtual Memory | Completed | 4-Level Paging, Map/Unmap/Protect/Translate, `CR3` Address-Space Switching, And `#PF` Diagnostics Verified In QEMU |
| 5 | Kernel Heap And Core Runtime | Completed | Freestanding String/Memory Utilities, Coalescing `16`-Byte Aligned Heap (`kmalloc`/`kcalloc`/`krealloc`/`kfree`), Expansion, And Boundary Tests Verified In QEMU |
| 6 | Timer And Scheduling | Completed | `8259` PIC Remap (`32..47`), `100 Hz` PIT Monotonic Timer, Assembly Context Switch, Preemptive Round-Robin Scheduler, And Multi-Thread Tests Verified In QEMU |
| 7 | Basic Device Drivers | Completed | Driver Registry, Serial, PIT Timer, PS/2 Keyboard, PCI Enumeration, And Q35 AHCI SATA Block Driver Verified In QEMU |
| 8 | Storage And Filesystem | Completed | VFS Abstraction, Custom From-Scratch Durgonix File System (`DFS V1`), Host `MakeDfsImage`, Read-Only + Read-Write + Persistence Verified In QEMU |
| 9 | User Mode And System Calls | Completed | `SYSCALL`/`SYSRET` ABI V1, Pointer Validation, `ELF64` User Loader (`/System/HelloUser.elf`), And Ring 3 `#PF` Containment (`/System/FaultUser.elf`) Verified In QEMU |
| 10 | User-Space Runtime And Shell | Completed | User C Runtime (`Crt0.asm`, `DosUserRuntime.c`), Expanded ABI V1 (`SYS_READ`..`SYS_FS_READ`), Interactive Shell (`/System/Shell.elf`), And Fault Isolation Verified In QEMU |
| 11 | Networking And Advanced Drivers | Completed | Intel `E1000`/`E1000E` NIC, `MC146818` RTC, Ethernet/ARP/IPv4/ICMP/UDP/TCP/DNS/Sockets, And Ring 3 `NetTest.elf` Verified In QEMU |
| 12 | Graphics And Desktop | Completed | Linear Framebuffer (`1280x800@32`), `IRQ12` PS/2 Mouse, `DosInputEvent`, User-Space `DosGfx`/Window Manager (`/System/Desktop.elf`) Verified In QEMU |
| 13 | Custom Bootloader And Installation | Completed | Custom PE32+ `BOOTX64.EFI`, Versioned `DOS Boot Protocol V1`, `DOSBootableDisk.img`, `InstallDOS.sh` Safety Guards, And Recovery Diagnostics Verified In QEMU |

## Phase 1 Completion Summary (Milestones 0 Through 13)

All Phase 1 Feature Milestones (**0 Through 13**) For **DOS — Durgonix Operating System V1** Are Implemented, Documented, And Verified Against The Phase 1 Baseline Regression Suite (`make clean && make && make test && make test-boot-fail && make test-disk-boot && make test-reboot && make test-pagefault && make test-exception`).

---

## Phase 2: System Stabilization & Release Engineering (`V1.0.0` Gate)

An Evidence-Based System-Wide Audit Established That `DOS V1` Requires Structured Security, Concurrency, Non-Destructive Boot, And Testing Remediations Prior To Tagging `V1.0.0` (See [Documentation/ReleaseReadiness.md](Documentation/ReleaseReadiness.md)).

| Phase 2 Stage | Priority | Focus Area | Primary Deliverables & Exit Criteria | Status |
| :--- | :--- | :--- | :--- | :--- |
| **Stage 2.0: System-Wide Audit** | `Gate 0` | Full Repository, Security, Reliability, Performance & Dependency Baseline | `SystemAudit.md`, `ArchitectureAudit.md`, `SecurityAudit.md`, `ReliabilityAudit.md`, `PerformanceReport.md`, `DependencyInventory.md`, `TestingStrategy.md`, `ReleaseReadiness.md` | **Done** |
| **Stage 2.1: Security & Integrity Blockers** | `P0` | `SYS_FS_LIST` Bounds, ELF Loader/Bootloader W^X & Guard Pages, Non-Destructive Boot, `framebuffer_map_for_user` Bounds, Bounded `SYS_EXEC` Recursion | Fix All 8 Identified P0 Blockers; Pass Negative Syscall & Malformed ELF Security Tests With Zero Panics Or Leaks | **Done** |
| **Stage 2.2: Concurrency & Protocol Stability** | `P1` | PIT Preemptive `scheduler_on_timer_tick`, `Spinlock` Protection Across Allocators/VFS/Drivers, UDP Queue Saturation Handling, `MakeDfsImage` Validation | Active Preemptive Scheduling Under Compute Load, Spinlock-Protected Shared State, Zero Overwrite On Full UDP Ring | **Done** |
| **Stage 2.3: Testing & Benchmarks** | `P2` | Host Unit Tests (`test-unit`), Adversarial Suite (`test-security`), Stress/Soak Suite (`test-stress`), `RDTSC` Calibration (`test-bench`), `Makefile` Toolchain Parity (`sgdisk`, `python3`, `qemu-img`) & Deterministic VDI (`ConvertToVdi.py`) | Automated Report Output In `Build/Reports/`, Zero Skipped Cases Across 10/10 Suites, Verified `PMM` Frame Conservation | **Done** |
| **Stage 2.4: Maintainability & V1.0.0 Gate** | `P3` | Modularize `Desktop.c` (`98.8 KiB` -> 6 Modules), Unify `8x8` Font Headers (`DosSharedFont8x8.h`), Sync `Architecture.md` & Docs | `10/10` Suites Passing Under `make test-all` | **Done** |

---

## Future Explorations (V2 Roadmap Candidates — Out Of V1.0.0 Scope)

1. Symmetric Multiprocessing (`SMP` AP Boot With `LAPIC`/`IOAPIC`).
2. Preemptive Multi-Process ELF Scheduling And Dynamic Per-Process Heap (`sbrk`/`mmap`).
3. Interactive Graphical Modules & Extended Driver Support Over `DOS V1` Framebuffer And Window Manager.
