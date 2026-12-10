# ADR 0001: Initial Temporary Boot Strategy Using Limine

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 1

## Context

DOS V1 Targets `x86_64` With UEFI Firmware As The Primary Execution Environment In QEMU. Writing A Custom UEFI Bootloader (`BOOTX64.EFI`), ELF Loader, Higher-Half Page-Table Builder, And `ExitBootServices()` Transition Simultaneously With The Initial Kernel Skeleton Would Mix Bootloader Bugs With Kernel Bugs And Delay Our First Reproducible Serial Boot.

## Decision

1. Adopt **Limine (`v9.x-binary`)** As A Temporary Bootloader For Milestones 1 Through 12.
2. Isolate All Limine-Specific Headers, Request Structs, And Parsing Logic Strictly Inside `Kernel/Architecture/X86_64/Boot/LimineAdapter.c` And `Boot/Limine/`.
3. Define A Kernel-Owned, Bootloader-Agnostic `BootInformation` Contract In `Kernel/Include/BootInfo.h` That Is Passed Into `kernel_main()`.
4. Replace Limine With Our Own Custom UEFI Bootloader In Milestone 13 By Implementing A New Adapter That Produces The Same `BootInformation` Structure.

## Consequences

- **Positive:**
  - The Kernel Starts Immediately In 64-Bit Long Mode With Higher-Half Paging, HHDM, Memory Map, And Optional Framebuffer Ready.
  - QEMU Can Boot Both UEFI (Via OVMF) And BIOS From A Single Reproducible ISO (`Build/DOSV1.iso`).
  - Kernel Subsystems (`KernelMain.c`, Memory Managers, Drivers) Have Zero Compile-Time Dependency On `limine.h`.
- **Negative / Limitations:**
  - Building The ISO Requires `xorriso` And Caching The `limine` Binary Release In `Build/Limine/`.
  - Custom Bootloader Features And UEFI Memory Map Ownership Are Deferred Until Milestone 13.
