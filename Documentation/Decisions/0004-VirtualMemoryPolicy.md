# ADR 0004: Virtual Memory Mapping Policy And Address-Space Model

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 4

## Context

**DOS V1** Enters `kernel_main()` With Limine's 4-Level Higher-Half Page Tables And HHDM Active. Milestone 4 Requires Kernel Page-Table Abstractions, `4 KiB` Mapping/Unmapping, Permission Updates, Address-Space Preservation Across `CR3` Switches, And Diagnostic `#PF` Handling.

## Decision

1. **Adopt `4`-Level Paging (`4 KiB` Standard Pages):**
   - Require `CR4.LA57 == 0` During `vmm_initialize()` And Enforce Canonical `48`-Bit Virtual Address Validation On Every VMM Operation.
2. **Access Page Tables Through The HHDM:**
   - Because All Physical RAM Is Linearly Mapped At `boot_info->hhdm_offset`, Any Newly Allocated Page-Table Frame From PMM Is Immediately Accessible Via `hhdm_offset + physical_address` Without Temporary Recursive Mapping Slots.
3. **Share Higher-Half Kernel Slots (`PML4[256..511]`):**
   - `vmm_create_address_space()` Allocates A Fresh `PML4` Frame, Clears Lower-Half Slots `0..255`, And Copies Slots `256..511` From The Kernel Root `PML4`. `vmm_destroy_address_space()` Reclaims Only Lower-Half Intermediate Tables (`0..255`).
4. **Preserve Bootloader Huge Pages:**
   - `vmm_translate()` Recognizes `1 GiB` (`PDPT.PS`) And `2 MiB` (`PD.PS`) Huge Pages. `4 KiB` Map/Unmap/Protect Operations Refuse To Corrupt Existing Huge-Page Entries.
5. **Enforce `IA32_EFER.NXE` Before `NX` Mappings:**
   - Enable `IA32_EFER.NXE` When Supported By CPUID So Data Pages Mapped With `VMM_FLAG_NO_EXECUTE` Never Trigger Reserved-Bit Page Faults.

## Consequences

- **Positive:**
  - Clean, Explicit Page-Table Manipulation Without Recursive-PML4 Complexity.
  - Switching `CR3` Between Address Spaces Preserves Kernel Code, Stack, HHDM, And Serial Drivers Seamlessly.
- **Negative / Limitations:**
  - Huge-Page Splitting (`2 MiB` Into `512 x 4 KiB`) Is Deferred Until Needed; Kernel Heap And User Spaces Will Map Fresh `4 KiB` Pages Directly.
