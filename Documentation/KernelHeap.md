# DOS V1 Kernel Heap And Core Runtime

## Purpose

Provide Dynamically Sized Kernel Memory Allocation (`kmalloc`, `kcalloc`, `krealloc`, `kfree`) And Freestanding String/Memory Utilities Without Any Host C Library Dependency.

## Virtual Address Window

The Kernel Heap Occupies A Dedicated Higher-Half Non-Executable Virtual Window Backed On Demand By `4 KiB` VMM Mappings And PMM Physical Frames:

- **Base Virtual Address:** `0xFFFFC00000000000` (`PML4` Index `384`)
- **Initial Committed Size:** `64 KiB` (`16` Pages) Mapped During `heap_initialize()`
- **Maximum Virtual Span:** `16 MiB` (`KERNEL_HEAP_MAX_BYTES`)
- **Page Permissions:** `VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE` (`W^X` Enforced)

Because `heap_initialize()` Maps Its Initial `PML4` Entry Inside `g_kernel_address_space`, All Subsequently Created Process Address Spaces Automatically Share The Kernel Heap Region.

## Block Layout And Alignment Rules

- Every Returned Allocation Pointer Is Guaranteed `16`-Byte Aligned (`HEAP_ALIGNMENT = 16`).
- Every Block Header (`HeapBlockHeader`, `48` Bytes) Stores:
  - `magic` (`0x444F534850424C4BULL`) For Header Corruption Detection
  - `payload_size` (Bytes Available After Header)
  - `prev` And `next` Pointers For Bidirectional Coalescing
  - `is_free` Status Flag

## Failure And Safety Semantics

- **Zero-Size Requests:** `kmalloc(0)` And `kcalloc(0, n)` Return `NULL`.
- **Overflow Protection:** `kcalloc()` Checks `count > SIZE_MAX / elem_size` Before Multiplying.
- **Invalid Free Detection:** `heap_try_free()` Rejects `NULL`, Out-Of-Bounds Pointers, Misaligned Pointers, Corrupted Magic Headers, And Double-Free Attempts. `kfree()` Panics If Given A Non-`NULL` Invalid Pointer.
- **Out-Of-Memory:** If Heap Expansion Exceeds `KERNEL_HEAP_MAX_BYTES` Or PMM Runs Out Of Physical Frames, Partial Mappings Are Rolled Back, A Diagnostic Message Is Logged Over COM1, And `NULL` Is Returned.
