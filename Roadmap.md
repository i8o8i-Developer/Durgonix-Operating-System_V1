# DOS V1 Roadmap

This Document Tracks All Development Milestones For **DOS — Durgonix Operating System V1**. Each Milestone Must Compile Cleanly, Pass Reproducible QEMU Verification, And Update Documentation Before Advancing.

## Milestone Summary

| Milestone | Title | Status | Notes |
|---|---|---|---|
| 0 | Environment Verification | Completed | WSL2 `Ubuntu-24.04` Toolchain Installed, Verified, And Recorded In `Documentation/DevelopmentEnvironment.md` |
| 1 | Bootable Kernel Skeleton | Completed | Verified Clean Build (`Build/DOSV1.iso`), QEMU OVMF UEFI Serial Boot Banner, And GDB Breakpoints (`kernel_entry`, `kernel_main`) |
| 2 | CPU And Architecture Foundations | Next | GDT, IDT, CPUID, Exception Handlers |
| 3 | Physical Memory Management | Pending | Bootloader Memory Map Parsing And Page Frame Allocator |
| 4 | Virtual Memory | Pending | 4-Level Paging, Map/Unmap, Page Fault Diagnostics |
| 5 | Kernel Heap And Core Runtime | Pending | Freestanding Utilities And Kernel Heap Allocator |
| 6 | Timer And Scheduling | Pending | Monotonic Tick Source, Kernel Threads, Context Switching |
| 7 | Basic Device Drivers | Pending | Timer, Keyboard, PCI Enumeration, Block Access |
| 8 | Storage And Filesystem | Pending | Block Interface And Virtual Filesystem |
| 9 | User Mode And System Calls | Pending | Ring 3 Transition, Syscall ABI, ELF Loader |
| 10 | User-Space Runtime And Shell | Pending | User C Runtime And Interactive Shell |
| 11 | Networking And Advanced Drivers | Pending | Network Device Driver, Ethernet, IP, UDP/TCP |
| 12 | Graphics And Desktop | Pending | Framebuffer Primitives, Input Events, Window Manager |
| 13 | Custom Bootloader And Installation | Pending | Custom UEFI Boot Application Replacing Limine |

## Next Immediate Tasks

1. Begin **Milestone 2 — CPU And Architecture Foundations**:
   - Document The `x86_64` CPU Boot State Entering `kernel_main`.
   - Implement CPUID Feature Inspection And Log Supported CPU Capabilities Over COM1.
   - Define And Load A Kernel-Owned GDT (`64-Bit` Code/Data Descriptors And TSS Placeholder).
   - Define And Load The IDT With Assembly Exception Stubs And A Fault Diagnostic Dump Path.
