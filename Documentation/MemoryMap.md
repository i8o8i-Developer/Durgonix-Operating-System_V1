# DOS V1 Memory Map (Physical And Virtual Layout)

## Virtual Address Layout (Milestones 1–3)

At Kernel Entry Under The Limine `x86_64` Boot Protocol, The CPU Is Running In 64-Bit Long Mode With 4-Level Paging Enabled:

| Virtual Address Range | Purpose | Notes |
|---|---|---|
| `0x0000000000000000` - `0x00007fffffffffff` | Lower Half (User Space Reserved) | Unused Until Milestone 9 |
| `0xffff800000000000`+ | Higher Half Direct Map (HHDM) | Physical Memory Offset Provided Dynamically By `BootInformation.hhdm_offset` |
| `0xffffffff80000000`+ | Kernel Image Base | Linked At `0xffffffff80000000` In `Kernel/Linker.ld` (`-mcmodel=kernel`) |

## Kernel Linker Sections (`Kernel/Linker.ld`)

All Segments Are Page-Aligned (`4096` Bytes / `0x1000`) With Separated Permissions:

1. `.limine_requests` (`PF_R`): Contains Limine Start Marker, Base Revision, Protocol Requests, And End Marker.
2. `.text` (`PF_R | PF_X`): Executable Kernel Machine Code (`Entry.asm`, C Functions).
3. `.rodata` (`PF_R`): Read-Only Constants And String Literals.
4. `.data` And `.bss` (`PF_R | PF_W`): Mutable Global Data And Zero-Initialized Static Buffers.

## Physical Memory Management (Milestone 3)

### Memory Region Classification

`LimineAdapter.c` Normalizes Bootloader Memory Map Entries Into `PhysicalMemoryRegion` Records Using Kernel-Owned `MemoryRegionType` Values:

- `MEMORY_REGION_USABLE`: Available General-Purpose RAM Safe For Page Frame Allocation After Reserving Bitmap Storage.
- `MEMORY_REGION_RESERVED`: Hardware Or Firmware Reserved Physical Range.
- `MEMORY_REGION_ACPI_RECLAIMABLE`: ACPI Tables (Reserved Until An ACPI Parser Explicitly Reclaims Them).
- `MEMORY_REGION_ACPI_NVS`: Non-Volatile ACPI Memory (Permanently Reserved).
- `MEMORY_REGION_BAD`: Defective Physical Memory (Permanently Reserved).
- `MEMORY_REGION_BOOTLOADER_RECLAIMABLE`: Bootloader Structures, Page Tables, And Initial Stack (Reserved During Early Boot).
- `MEMORY_REGION_KERNEL_AND_MODULES`: Kernel ELF Segments And Loaded Modules (Permanently Reserved).
- `MEMORY_REGION_FRAMEBUFFER`: Video Framebuffer Memory (Permanently Reserved).

### Frame Allocator Rules

1. **Frame Size:** `4096` Bytes (`PAGE_SIZE`).
2. **Default State:** All Tracked Frames Start Marked Allocated (`1`) Before Freeing Valid Usable Regions.
3. **Alignment Policy:** Usable Spans Are Aligned Inward (`align_up(base)`, `align_down(end)`) So Partial Boundary Pages Are Never Issued As Free. Non-Usable Spans Are Aligned Outward (`align_down(base)`, `align_up(end)`) So Overlapping Pages Are Conservatively Protected.
4. **Reserved Guarantees:** Physical Frame `0` (`0x0000..0x0FFF`), The Bitmap Backing Pages, And All Non-Usable Regions Cannot Be Allocated Or Freed.
