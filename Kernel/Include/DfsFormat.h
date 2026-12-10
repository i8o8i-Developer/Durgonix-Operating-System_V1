#ifndef DOS_KERNEL_DFS_FORMAT_H
#define DOS_KERNEL_DFS_FORMAT_H

#include <stddef.h>
#include <stdint.h>

#define DFS_MAGIC                 0x445552474F4E4446ULL /* "DURGONDF" */
#define DFS_SIGNATURE             "DURGONIX_DFS_V1"
#define DFS_FORMAT_VERSION        1U
#define DFS_BLOCK_SIZE            4096U
#define DFS_SECTORS_PER_BLOCK     8U
#define DFS_SUPERBLOCK_BLOCK      1U
#define DFS_ROOT_INODE_ID         1U
#define DFS_DIRECT_BLOCK_COUNT    16U
#define DFS_INDIRECT_POINTERS     (DFS_BLOCK_SIZE / sizeof(uint32_t))
#define DFS_MAX_FILE_BLOCKS       (DFS_DIRECT_BLOCK_COUNT + DFS_INDIRECT_POINTERS)
#define DFS_MAX_NAME_LEN          55U
#define DFS_INODES_PER_BLOCK      (DFS_BLOCK_SIZE / sizeof(DfsInode))
#define DFS_DIR_ENTRIES_PER_BLOCK (DFS_BLOCK_SIZE / sizeof(DfsDirEntry))

typedef enum DfsNodeType {
    DFS_NODE_FREE = 0,
    DFS_NODE_FILE = 1,
    DFS_NODE_DIRECTORY = 2
} DfsNodeType;

typedef enum DfsPermissions {
    DFS_PERM_READ  = (1U << 0),
    DFS_PERM_WRITE = (1U << 1),
    DFS_PERM_EXEC  = (1U << 2)
} DfsPermissions;

typedef struct __attribute__((packed)) DfsSuperblock {
    uint64_t magic;
    char signature[16];
    uint32_t version;
    uint32_t block_size;
    uint32_t total_blocks;
    uint32_t bitmap_start_block;
    uint32_t bitmap_block_count;
    uint32_t inode_table_start_block;
    uint32_t inode_table_block_count;
    uint32_t inode_count;
    uint32_t data_start_block;
    uint32_t root_inode;
    uint32_t free_block_count;
    uint32_t free_inode_count;
    uint32_t checksum;
    uint8_t padding[DFS_BLOCK_SIZE - 76U];
} DfsSuperblock;

typedef struct __attribute__((packed)) DfsInode {
    uint32_t inode_id;
    uint16_t type;
    uint16_t permissions;
    uint64_t size_bytes;
    uint32_t link_count;
    uint32_t parent_inode;
    uint64_t created_tick;
    uint64_t modified_tick;
    uint32_t direct_blocks[DFS_DIRECT_BLOCK_COUNT];
    uint32_t indirect_block;
    uint8_t reserved[20];
} DfsInode;

typedef struct __attribute__((packed)) DfsDirEntry {
    uint32_t inode_id;
    uint8_t entry_type;
    uint8_t name_length;
    uint8_t reserved[2];
    char name[56];
} DfsDirEntry;

_Static_assert(sizeof(DfsSuperblock) == DFS_BLOCK_SIZE, "DfsSuperblock Must Be 4096 Bytes");
_Static_assert(sizeof(DfsInode) == 128U, "DfsInode Must Be 128 Bytes");
_Static_assert(sizeof(DfsDirEntry) == 64U, "DfsDirEntry Must Be 64 Bytes");

static inline uint32_t dfs_compute_superblock_checksum(const DfsSuperblock *sb) {
    const uint8_t *bytes = (const uint8_t *)sb;
    size_t len = offsetof(DfsSuperblock, checksum);
    uint32_t hash = 2166136261U;
    for (size_t i = 0U; i < len; i++) {
        hash ^= (uint32_t)bytes[i];
        hash *= 16777619U;
    }
    return hash;
}

#endif
