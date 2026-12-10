# ADR 0005: Coalescing Block Kernel Heap Allocator

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 5

## Context

Subsystems Starting In Milestone 6 (Threads, Scheduler Queues, Device Lists, VFS Nodes, And `DFS V1` Structures) Require Dynamic Arbitrary-Size Kernel Allocations Above Raw `4 KiB` Page Granularity.

## Decision

1. **Coalescing Doubly-Linked Block Allocator:**
   - Manage A Contiguous Higher-Half Virtual Region (`0xFFFFC00000000000`, Growable Up To `16 MiB`) Using `48`-Byte `16`-Byte-Aligned `HeapBlockHeader` Nodes.
2. **Strict `16`-Byte Alignment:**
   - Align All Requested Sizes Up To `16` Bytes So Returned Pointers Satisfy Every Standard `x86_64` ABI Alignment Requirement.
3. **Magic Guard And Checked Free Path:**
   - Guard Every Header With `HEAP_BLOCK_MAGIC` And Expose Both `heap_try_free()` (Returning `bool` For Unit Tests) And `kfree()` (Panicking On Non-`NULL` Invalid/Double Frees).
4. **Defined OOM Rollback:**
   - Multi-Page Expansion Maps Pages One By One Via `pmm_allocate_frame()` + `vmm_map_page()`; On Failure, Any Newly Mapped Pages Are Unmapped And Freed Before Returning `NULL`.

## Consequences

- **Positive:**
  - Adjacent Free Blocks Merge Immediately, Reducing Fragmentation.
  - Full Structural Integrity Can Be Audited At Any Time Via `heap_verify_integrity()`.
- **Negative / Limitations:**
  - Single-Core Access Only Until Spinlocks Are Introduced Alongside Multitasking In Milestone 6.
