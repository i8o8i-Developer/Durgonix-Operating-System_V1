# Durgonix File System (`DFS V1`) Specification

## Design Philosophy

**Durgonix File System (`DFS V1`)** Is A Custom, Independently Designed `4 KiB` Block-Based Filesystem Built From Scratch For **DOS V1**. It Prioritizes Simplicity, Transparent On-Disk Structures, Explicit Checksum Verification, And Full Kernel Ownership Without Adopting FAT, Ext2, Or Any External Filesystem Format.

## On-Disk Geometry (`4096`-Byte Blocks)

Every Block Consists Of `8` Contiguous `512`-Byte Sectors (`DFS_BLOCK_SIZE = 4096`).

```text
Block 0                  : Reserved Boot / Partition Guard (4096 Bytes)
Block 1                  : DfsSuperblock (4096 Bytes, FNV-1a Checksummed)
Blocks 2 .. 2+B-1        : Block Allocation Bitmap (1 Bit Per 4 KiB Block)
Blocks 2+B .. 2+B+I-1    : Inode Table (128-Byte DfsInode Entries, 32 Per Block)
Blocks DataStart .. End  : Data Blocks (Directory Entry Tables And File Data)
```

## On-Disk Structures (`Kernel/Include/DfsFormat.h`)

### Superblock (`DfsSuperblock`, Block `1`)

| Field | Size | Purpose |
|---|---|---|
| `magic` | 8 Bytes | `0x445552474F4E4446ULL` (`"DURGONDF"`) |
| `signature` | 16 Bytes | Human-Readable `"DURGONIX_DFS_V1\0"` |
| `version` | 4 Bytes | Format Version (`1`) |
| `block_size` | 4 Bytes | Block Size In Bytes (`4096`) |
| `total_blocks` | 4 Bytes | Total `4 KiB` Blocks On Volume |
| `bitmap_start_block` | 4 Bytes | First Block Of Allocation Bitmap (`2`) |
| `bitmap_block_count` | 4 Bytes | Number Of Bitmap Blocks |
| `inode_table_start_block` | 4 Bytes | First Block Of Inode Table |
| `inode_table_block_count` | 4 Bytes | Number Of Inode Table Blocks |
| `inode_count` | 4 Bytes | Total Inode Slots (`InodeBlocks * 32`) |
| `data_start_block` | 4 Bytes | First Allocatable Data Block |
| `root_inode` | 4 Bytes | Root Directory Inode Index (`1`) |
| `free_block_count` | 4 Bytes | Current Free Data Blocks |
| `free_inode_count` | 4 Bytes | Current Free Inodes |
| `checksum` | 4 Bytes | `FNV-1a` 32-Bit Checksum Over Superblock Header |

### Inode (`DfsInode`, `128` Bytes)

- `inode_id` (`1`-Based; `0` Reserved As Invalid)
- `type` (`DFS_NODE_FREE`, `DFS_NODE_FILE`, `DFS_NODE_DIRECTORY`)
- `permissions` (`DFS_PERM_READ`, `DFS_PERM_WRITE`, `DFS_PERM_EXEC`)
- `size_bytes` (`uint64_t`)
- `parent_inode` (`uint32_t`)
- `direct_blocks[16]` (`16 x 4 KiB = 64 KiB` Direct Addressing)
- `indirect_block` (`1024 x 4 KiB = 4 MiB` Single-Indirect Block Addressing; Maximum File Size `4160 KiB`)

### Directory Entry (`DfsDirEntry`, `64` Bytes)

- `inode_id` (`0` Indicates Empty Slot)
- `entry_type` (`DFS_NODE_FILE` Or `DFS_NODE_DIRECTORY`)
- `name_length` (`1..55`)
- `name[56]` (`NUL`-Terminated UTF-8/ASCII Component Name)

## Virtual Filesystem (`VFS`) Integration

The VFS Layer (`Kernel/Include/Vfs.h`) Decouples Callers From `DFS V1` Internals By Providing Path Normalization, Open File Descriptor Management, Read-Only Mount Enforcement, And Typed `VfsStatus` Error Codes.
