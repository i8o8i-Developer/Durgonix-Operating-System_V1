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
| 9 | User Mode And System Calls | Next | Ring 3 Transition, Syscall ABI, ELF Loader, And Process Isolation |
| 10 | User-Space Runtime And Shell | Pending | User C Runtime And Interactive Shell |
| 11 | Networking And Advanced Drivers | Pending | Network Device Driver, Ethernet, IP, UDP/TCP |
| 12 | Graphics And Desktop | Pending | Framebuffer Primitives, Input Events, Window Manager |
| 13 | Custom Bootloader And Installation | Pending | Custom UEFI Boot Application Replacing Limine |

## Next Immediate Tasks

1. Begin **Milestone 9 — User Mode And System Calls**:
   - Define The User/Kernel Boundary (`RSP0` In `TSS`, `SYSCALL`/`SYSRET` MSR Setup Or `int 0x80`, And User Page Permissions).
   - Define A Versioned System Call ABI (`SYS_WRITE`, `SYS_EXIT`, `SYS_READ`, `SYS_GETPID`, `SYS_OPEN`, `SYS_CLOSE`).
   - Validate All User-Space Pointers And Lengths Before Dereferencing In Kernel Mode.
   - Implement A Minimal ELF64 User Program Loader Backed By `VFS`/`DFS V1` Or Embedded Test Image And Verify Ring 3 Execution + Fault Isolation In QEMU.
