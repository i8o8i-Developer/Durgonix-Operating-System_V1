# DOS V1 Memory Map (Initial Higher-Half Layout)

## Virtual Address Layout (Milestone 1)

At Kernel Entry Under The Limine `x86_64` Boot Protocol, The CPU Is Running In 64-Bit Long Mode With 4-Level Paging Enabled:

| Virtual Address Range | Purpose | Notes |
|---|---|---|
| `0x0000000000000000` - `0x00007fffffffffff` | Lower Half (User Space Reserved) | Unused In Milestone 1 |
| `0xffff800000000000`+ | Higher Half Direct Map (HHDM) | Physical Memory Offset Provided Dynamically By `BootInformation.hhdm_offset` |
| `0xffffffff80000000`+ | Kernel Image Base | Linked At `0xffffffff80000000` In `Kernel/Linker.ld` (`-mcmodel=kernel`) |

## Kernel Linker Sections (`Kernel/Linker.ld`)

All Segments Are Page-Aligned (`4096` Bytes / `0x1000`) With Separated Permissions:

1. `.limine_requests` (`PF_R`): Contains Limine Start Marker, Base Revision, Protocol Requests, And End Marker.
2. `.text` (`PF_R | PF_X`): Executable Kernel Machine Code (`Entry.asm`, C Functions).
3. `.rodata` (`PF_R`): Read-Only Constants And String Literals.
4. `.data` And `.bss` (`PF_R | PF_W`): Mutable Global Data And Zero-Initialized Static Buffers.

## Physical Memory Map Policy

In Milestone 1, The Kernel Reads Only The Summary Statistics (Entry Count And Total Usable Memory) From The Bootloader Memory Map Without Modifying Any Page Tables Or Allocating Physical Frames. Full Memory Region Parsing And Physical Frame Management Begin In Milestone 3.
