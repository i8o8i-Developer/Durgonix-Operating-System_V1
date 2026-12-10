# ADR 0003: Physical Memory Frame Bitmap Allocator

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 3

## Context

**DOS V1** Needs A Physical Page Frame Allocator (`4 KiB` Frames) Backed By The Bootloader Memory Map. Physical Memory Reported By UEFI/Limine Is Non-Contiguous And Interleaved With Reserved Firmware Holes, ACPI Tables, Bootloader Reclaimable Regions, Kernel Image Memory, And Framebuffer MMIO.

## Decision

1. **Bitmap Allocator Over `4 KiB` Physical Frames:**
   - Represent Each `4096`-Byte Physical Page Frame As One Bit (`1 = Allocated Or Reserved`, `0 = Free`).
   - Size The Bitmap Up To The Highest `MEMORY_REGION_USABLE` End Address Rather Than Including High MMIO Holes (Such As PCIe Or LAPIC Ranges Near `4 GiB`), Avoiding Wasted Bitmap Memory For Unbacked Address Space.
2. **Safe-By-Default Initialization:**
   - Initialize Every Bit To `1` (`Reserved`) Before Processing Usable Regions.
   - Mark Only Page-Aligned Interior Spans Of `MEMORY_REGION_USABLE` Regions As Free (`0`), Then Explicitly Re-Reserve Frame `0` (`0x0000..0x0FFF`), All Non-Usable Regions (Rounded Outward To Page Boundaries), And The Bitmap's Own Backing Frames.
3. **Zero As Invalid/OOM Sentinel:**
   - Because Frame `0` Is Permanently Reserved, `pmm_allocate_frame()` Uses `0` To Signal Out-Of-Memory Without Ambiguity.
4. **HHDM Access For Bitmap Storage:**
   - Place The Bitmap Inside The First Contiguous Usable Physical Region Large Enough To Hold `bitmap_size_bytes` (At Or Above `0x1000`), Accessed In Virtual Space Through `boot_info->hhdm_offset + bitmap_phys_base`.
5. **Strict Release Validation:**
   - `pmm_free_frame()` Rejects Unaligned Addresses, Out-Of-Bounds Addresses, Permanently Reserved Frames (Frame `0`, Bitmap Frames, And Non-Usable Firmware/Kernel/Bootloader Regions), And Double-Free Attempts.

## Consequences

- **Positive:**
  - Simple, Deterministic, Transparent State With Zero Heap Dependency.
  - O(1) Free And Bounds/Double-Free Verification By Physical Address.
  - Reserved Regions Are Structurally Protected From Both Allocation And Accidental Release.
- **Negative / Limitations:**
  - Single-Frame Allocation Scans The Bitmap (`O(N)` Worst Case, Accelerated By Word-Level `uint64_t` Scanning And A Next-Free Cursor). Multi-Page Contiguous Allocation Can Be Built On Top Later If Needed.
