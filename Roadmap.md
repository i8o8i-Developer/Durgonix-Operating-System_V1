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

## Project Completion Summary

All Planned Milestones (**0 Through 13**) For **DOS — Durgonix Operating System V1** Are Now Completed, Documented, And Verified In QEMU Under Full Regression Testing (`make clean && make && make test && make test-boot-fail && make test-disk-boot && make test-reboot && make test-pagefault && make test-exception`).

Recommended Next Explorations (V2 Roadmap Candidates):

1. Symmetric Multiprocessing (`SMP` AP Boot With LAPIC/IOAPIC).
2. Preemptive Multi-Process ELF Scheduling And Dynamic Per-Process Heap (`sbrk`/`mmap`).
3. Interactive Graphical Applications Over `DOS V1` Framebuffer And Window Manager.
