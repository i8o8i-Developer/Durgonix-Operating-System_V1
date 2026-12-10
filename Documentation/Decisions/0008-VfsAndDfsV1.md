# ADR 0008: Virtual Filesystem And Custom Durgonix File System (DFS V1)

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 8

## Context

**DOS V1** Needs A Virtual Filesystem Abstraction And An Independently Designed, Readable On-Disk Filesystem Backed By Our `BlockDevice` Interface (`AHCI` SATA In QEMU) Without Reusing External Filesystem Formats.

## Decision

1. **Filesystem-Agnostic VFS Layer (`Vfs.h` / `Vfs.c`):**
   - Expose Path-Based `vfs_open`, `vfs_read`, `vfs_write`, `vfs_seek`, `vfs_close`, `vfs_stat`, `vfs_create_directory`, `vfs_remove`, And `vfs_list_directory` Over A Pluggable `FileSystemDriver` Interface.
2. **Custom `DFS V1` Format (`4 KiB` Blocks, Checksummed Superblock, Bitmap, Inodes, Directories):**
   - Reserve Block `0`, Store A Checksummed `DfsSuperblock` At Block `1`, Track Free Blocks In A `4 KiB`-Aligned Bitmap, Store `128`-Byte `DfsInode` Records (`16` Direct + `1` Single-Indirect Block), And Store `64`-Byte Human-Readable `DfsDirEntry` Records.
3. **Read-Only Verification Before Write Activation:**
   - Support Explicit `read_only` Mounting In `vfs_mount_root()` So Read-Only Operations Can Be Verified Against A Host-Generated `DFS V1` Image (`Tools/MakeDfsImage.c`) Before Remounting Read-Write To Test File/Directory Creation, Multi-Block Writes, Deletion, And Persistence Across Remount.

## Consequences

- **Positive:**
  - Every Byte On Disk Follows A Simple, Self-Documented Specification Owned Completely By **DOS V1**.
  - On-Disk Corruption, Invalid Paths, Read-Only Violations, And Storage I/O Errors Produce Clear `VfsStatus` Diagnostics.
- **Negative / Limitations:**
  - Single-Indirect Addressing Caps Individual Files At `4160 KiB` (`4 MiB + 64 KiB`) In `DFS V1`; Double-Indirect Or Extent Trees Can Be Added In `DFS V2` Later.
