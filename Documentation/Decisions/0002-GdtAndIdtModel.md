# ADR 0002: Kernel GDT, TSS, And IDT Exception Model

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 2

## Context

Limine Enters The Kernel In 64-Bit Long Mode With A Temporary Bootloader GDT And No Kernel IDT. Any CPU Exception Or Reclaimed Bootloader Descriptor Memory Would Cause An Immediate Triple Fault And QEMU Reset Without Diagnostics.

## Decision

1. Define A Kernel-Owned 64-Bit GDT With Five 8-Byte Descriptors (`Null`, `Kernel Code 0x08`, `Kernel Data 0x10`, `User Data 0x18`, `User Code 0x20`) Plus One 16-Byte 64-Bit TSS Descriptor (`0x28`).
2. Allocate A Dedicated `8 KiB` Double-Fault Stack (`IST1`) Referenced By The TSS And Assign `IST = 1` To IDT Vector `8` (`#DF`).
3. Populate All `256` IDT Entries With Interrupt Gates (`0x8E`, `DPL = 0`) Pointing To Assembly Stubs That Normalize Hardware Error Codes Into A Uniform `InterruptFrame` Structure.
4. Halt Permanently (`cli; hlt`) In `exception_dispatch()` After Logging Full Fault Diagnostics To COM1 Until Recoverable Fault Handling (Such As User-Mode Fault Termination Or Demand Paging) Is Explicitly Added In Later Milestones.

## Consequences

- **Positive:**
  - Kernel Segment Descriptors Are Independent Of Bootloader Memory.
  - Every Architectural Exception (`0..31`) And Unexpected Vector (`32..255`) Produces Clear Register And Control-Register Diagnostics Over COM1 Rather Than Silently Continuing Or Triple-Faulting.
  - User-Space Selectors (`0x18` / `0x20`) Are Already Ordered For Future `SYSRET` Compatibility.
- **Negative / Limitations:**
  - All CPU Exceptions Currently Halt The System; Recoverable Page-Fault Handling Will Be Added In Milestone 4 And User-Mode Fault Containment In Milestone 9.
