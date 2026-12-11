#include "DfsFileSystem.h"
#include "FreestandingRuntime.h"
#include "KernelHeap.h"
#include "Serial.h"
#include "Timer.h"

#include <stddef.h>

typedef struct DfsContext {
    const BlockDevice *device;
    bool read_only;
    DfsSuperblock sb;
    uint8_t *scratch_block;
} DfsContext;

static VfsStatus dfs_read_block(const DfsContext *ctx, uint32_t block_index, void *buffer) {
    if (ctx == NULL || ctx->device == NULL || buffer == NULL || block_index >= ctx->sb.total_blocks) {
        return VFS_ERR_IO;
    }

    uint64_t lba = (uint64_t)block_index * (uint64_t)DFS_SECTORS_PER_BLOCK;
    if (block_device_read(ctx->device, lba, DFS_SECTORS_PER_BLOCK, buffer) != DRIVER_STATUS_OK) {
        return VFS_ERR_IO;
    }
    return VFS_OK;
}

static VfsStatus dfs_write_block(const DfsContext *ctx, uint32_t block_index, const void *buffer) {
    if (ctx == NULL || ctx->device == NULL || buffer == NULL || block_index >= ctx->sb.total_blocks) {
        return VFS_ERR_IO;
    }
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }

    uint64_t lba = (uint64_t)block_index * (uint64_t)DFS_SECTORS_PER_BLOCK;
    if (block_device_write(ctx->device, lba, DFS_SECTORS_PER_BLOCK, buffer) != DRIVER_STATUS_OK) {
        return VFS_ERR_IO;
    }
    return VFS_OK;
}

static VfsStatus dfs_sync_superblock(DfsContext *ctx) {
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }
    ctx->sb.checksum = dfs_compute_superblock_checksum(&ctx->sb);
    return dfs_write_block(ctx, DFS_SUPERBLOCK_BLOCK, &ctx->sb);
}

static VfsStatus dfs_read_inode(const DfsContext *ctx, uint32_t inode_id, DfsInode *out_inode) {
    if (ctx == NULL || out_inode == NULL || inode_id == 0U || inode_id > ctx->sb.inode_count) {
        return VFS_ERR_INVALID_ARG;
    }

    uint32_t zero_index = inode_id - 1U;
    uint32_t block_offset = zero_index / (uint32_t)DFS_INODES_PER_BLOCK;
    uint32_t slot_index = zero_index % (uint32_t)DFS_INODES_PER_BLOCK;
    uint32_t disk_block = ctx->sb.inode_table_start_block + block_offset;

    VfsStatus status = dfs_read_block(ctx, disk_block, ctx->scratch_block);
    if (status != VFS_OK) {
        return status;
    }

    const DfsInode *table = (const DfsInode *)(const void *)ctx->scratch_block;
    *out_inode = table[slot_index];
    return VFS_OK;
}

static VfsStatus dfs_write_inode(const DfsContext *ctx, uint32_t inode_id, const DfsInode *inode) {
    if (ctx == NULL || inode == NULL || inode_id == 0U || inode_id > ctx->sb.inode_count) {
        return VFS_ERR_INVALID_ARG;
    }
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }

    uint32_t zero_index = inode_id - 1U;
    uint32_t block_offset = zero_index / (uint32_t)DFS_INODES_PER_BLOCK;
    uint32_t slot_index = zero_index % (uint32_t)DFS_INODES_PER_BLOCK;
    uint32_t disk_block = ctx->sb.inode_table_start_block + block_offset;

    VfsStatus status = dfs_read_block(ctx, disk_block, ctx->scratch_block);
    if (status != VFS_OK) {
        return status;
    }

    DfsInode *table = (DfsInode *)(void *)ctx->scratch_block;
    table[slot_index] = *inode;
    return dfs_write_block(ctx, disk_block, ctx->scratch_block);
}

static VfsStatus dfs_allocate_block(DfsContext *ctx, uint32_t *out_block) {
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }
    if (ctx->sb.free_block_count == 0U) {
        return VFS_ERR_NO_SPACE;
    }

    uint8_t *bitmap_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (bitmap_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    for (uint32_t bm_idx = 0U; bm_idx < ctx->sb.bitmap_block_count; bm_idx++) {
        uint32_t disk_bm_block = ctx->sb.bitmap_start_block + bm_idx;
        VfsStatus status = dfs_read_block(ctx, disk_bm_block, bitmap_block);
        if (status != VFS_OK) {
            kfree(bitmap_block);
            return status;
        }

        for (uint32_t byte_idx = 0U; byte_idx < DFS_BLOCK_SIZE; byte_idx++) {
            if (bitmap_block[byte_idx] == 0xFFU) {
                continue;
            }
            for (uint32_t bit = 0U; bit < 8U; bit++) {
                uint8_t mask = (uint8_t)(1U << bit);
                if ((bitmap_block[byte_idx] & mask) != 0U) {
                    continue;
                }

                uint32_t candidate = (bm_idx * DFS_BLOCK_SIZE * 8U) + (byte_idx * 8U) + bit;
                if (candidate < ctx->sb.data_start_block || candidate >= ctx->sb.total_blocks) {
                    continue;
                }

                bitmap_block[byte_idx] |= mask;
                status = dfs_write_block(ctx, disk_bm_block, bitmap_block);
                kfree(bitmap_block);
                if (status != VFS_OK) {
                    return status;
                }

                memzero(ctx->scratch_block, DFS_BLOCK_SIZE);
                status = dfs_write_block(ctx, candidate, ctx->scratch_block);
                if (status != VFS_OK) {
                    return status;
                }

                ctx->sb.free_block_count--;
                status = dfs_sync_superblock(ctx);
                if (status != VFS_OK) {
                    return status;
                }

                *out_block = candidate;
                return VFS_OK;
            }
        }
    }

    kfree(bitmap_block);
    return VFS_ERR_NO_SPACE;
}

static VfsStatus dfs_free_block(DfsContext *ctx, uint32_t block_index) {
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }
    if (block_index < ctx->sb.data_start_block || block_index >= ctx->sb.total_blocks) {
        return VFS_ERR_CORRUPT_FS;
    }

    uint32_t bm_block_offset = block_index / (DFS_BLOCK_SIZE * 8U);
    uint32_t bit_in_block = block_index % (DFS_BLOCK_SIZE * 8U);
    uint32_t byte_idx = bit_in_block / 8U;
    uint8_t bit_mask = (uint8_t)(1U << (bit_in_block % 8U));

    if (bm_block_offset >= ctx->sb.bitmap_block_count) {
        return VFS_ERR_CORRUPT_FS;
    }

    uint32_t disk_bm_block = ctx->sb.bitmap_start_block + bm_block_offset;
    VfsStatus status = dfs_read_block(ctx, disk_bm_block, ctx->scratch_block);
    if (status != VFS_OK) {
        return status;
    }

    if ((ctx->scratch_block[byte_idx] & bit_mask) == 0U) {
        return VFS_ERR_CORRUPT_FS;
    }

    ctx->scratch_block[byte_idx] &= (uint8_t)(~bit_mask);
    status = dfs_write_block(ctx, disk_bm_block, ctx->scratch_block);
    if (status != VFS_OK) {
        return status;
    }

    ctx->sb.free_block_count++;
    return dfs_sync_superblock(ctx);
}

static VfsStatus dfs_allocate_inode(DfsContext *ctx, uint32_t *out_inode_id) {
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }
    if (ctx->sb.free_inode_count == 0U) {
        return VFS_ERR_NO_SPACE;
    }

    for (uint32_t id = 1U; id <= ctx->sb.inode_count; id++) {
        DfsInode inode;
        VfsStatus status = dfs_read_inode(ctx, id, &inode);
        if (status != VFS_OK) {
            return status;
        }
        if (inode.type == DFS_NODE_FREE) {
            *out_inode_id = id;
            return VFS_OK;
        }
    }

    return VFS_ERR_NO_SPACE;
}

static VfsStatus dfs_get_block_for_inode(DfsContext *ctx,
                                         DfsInode *inode,
                                         uint32_t logical_block,
                                         bool allocate,
                                         uint32_t *out_disk_block,
                                         bool *out_inode_dirty) {
    if (logical_block >= DFS_MAX_FILE_BLOCKS) {
        return VFS_ERR_NO_SPACE;
    }

    if (logical_block < DFS_DIRECT_BLOCK_COUNT) {
        uint32_t blk = inode->direct_blocks[logical_block];
        if (blk == 0U) {
            if (!allocate) {
                *out_disk_block = 0U;
                return VFS_OK;
            }
            VfsStatus status = dfs_allocate_block(ctx, &blk);
            if (status != VFS_OK) {
                return status;
            }
            inode->direct_blocks[logical_block] = blk;
            *out_inode_dirty = true;
        } else if (blk < ctx->sb.data_start_block || blk >= ctx->sb.total_blocks) {
            return VFS_ERR_CORRUPT_FS;
        }
        *out_disk_block = blk;
        return VFS_OK;
    }

    uint32_t ind_idx = logical_block - DFS_DIRECT_BLOCK_COUNT;
    if (inode->indirect_block == 0U) {
        if (!allocate) {
            *out_disk_block = 0U;
            return VFS_OK;
        }
        uint32_t ind_blk = 0U;
        VfsStatus status = dfs_allocate_block(ctx, &ind_blk);
        if (status != VFS_OK) {
            return status;
        }
        inode->indirect_block = ind_blk;
        *out_inode_dirty = true;
    } else if (inode->indirect_block < ctx->sb.data_start_block || inode->indirect_block >= ctx->sb.total_blocks) {
        return VFS_ERR_CORRUPT_FS;
    }

    uint32_t *indirect_table = (uint32_t *)kmalloc(DFS_BLOCK_SIZE);
    if (indirect_table == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    VfsStatus status = dfs_read_block(ctx, inode->indirect_block, indirect_table);
    if (status != VFS_OK) {
        kfree(indirect_table);
        return status;
    }

    uint32_t blk = indirect_table[ind_idx];
    if (blk == 0U && allocate) {
        status = dfs_allocate_block(ctx, &blk);
        if (status != VFS_OK) {
            kfree(indirect_table);
            return status;
        }
        indirect_table[ind_idx] = blk;
        status = dfs_write_block(ctx, inode->indirect_block, indirect_table);
        if (status != VFS_OK) {
            kfree(indirect_table);
            return status;
        }
    } else if (blk != 0U && (blk < ctx->sb.data_start_block || blk >= ctx->sb.total_blocks)) {
        kfree(indirect_table);
        return VFS_ERR_CORRUPT_FS;
    }

    kfree(indirect_table);
    *out_disk_block = blk;
    return VFS_OK;
}

static VfsNodeType convert_inode_type(uint16_t dfs_type) {
    if (dfs_type == DFS_NODE_FILE) {
        return VFS_NODE_FILE;
    }
    if (dfs_type == DFS_NODE_DIRECTORY) {
        return VFS_NODE_DIRECTORY;
    }
    return VFS_NODE_UNKNOWN;
}

static VfsStatus dfs_find_in_directory(DfsContext *ctx,
                                       const DfsInode *dir_inode,
                                       const char *name,
                                       uint32_t *out_child_inode_id) {
    if (dir_inode->type != DFS_NODE_DIRECTORY) {
        return VFS_ERR_NOT_A_DIRECTORY;
    }

    uint64_t total_slots = dir_inode->size_bytes / sizeof(DfsDirEntry);
    uint64_t slot = 0ULL;
    uint32_t logical_blk = 0U;

    uint8_t *dir_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (dir_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    DfsInode mutable_copy = *dir_inode;
    while (slot < total_slots) {
        uint32_t disk_blk = 0U;
        bool dirty = false;
        VfsStatus status = dfs_get_block_for_inode(ctx, &mutable_copy, logical_blk, false, &disk_blk, &dirty);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }
        if (disk_blk == 0U) {
            break;
        }

        status = dfs_read_block(ctx, disk_blk, dir_block);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }

        const DfsDirEntry *entries = (const DfsDirEntry *)(const void *)dir_block;
        for (size_t i = 0U; i < DFS_DIR_ENTRIES_PER_BLOCK && slot < total_slots; i++, slot++) {
            if (entries[i].inode_id != 0U && cstr_compare(entries[i].name, name) == 0) {
                *out_child_inode_id = entries[i].inode_id;
                kfree(dir_block);
                return VFS_OK;
            }
        }
        logical_blk++;
    }

    kfree(dir_block);
    return VFS_ERR_NOT_FOUND;
}

static VfsStatus dfs_resolve_path(DfsContext *ctx,
                                  const char *path,
                                  bool resolve_parent,
                                  uint32_t *out_inode_id,
                                  char *out_leaf_name) {
    if (cstr_compare(path, "/") == 0) {
        if (resolve_parent) {
            return VFS_ERR_INVALID_PATH;
        }
        *out_inode_id = ctx->sb.root_inode;
        return VFS_OK;
    }

    uint32_t current_inode_id = ctx->sb.root_inode;
    const char *cursor = path + 1;

    while (*cursor != '\0') {
        char component[VFS_MAX_NAME_LEN + 1U];
        size_t len = 0U;
        while (cursor[len] != '\0' && cursor[len] != '/') {
            if (len >= VFS_MAX_NAME_LEN) {
                return VFS_ERR_INVALID_PATH;
            }
            component[len] = cursor[len];
            len++;
        }
        component[len] = '\0';

        bool is_last = (cursor[len] == '\0');
        if (resolve_parent && is_last) {
            DfsInode parent_inode;
            VfsStatus status = dfs_read_inode(ctx, current_inode_id, &parent_inode);
            if (status != VFS_OK) {
                return status;
            }
            if (parent_inode.type != DFS_NODE_DIRECTORY) {
                return VFS_ERR_NOT_A_DIRECTORY;
            }
            *out_inode_id = current_inode_id;
            if (out_leaf_name != NULL) {
                (void)cstr_copy_bounded(out_leaf_name, component, VFS_MAX_NAME_LEN + 1U);
            }
            return VFS_OK;
        }

        DfsInode current_inode;
        VfsStatus status = dfs_read_inode(ctx, current_inode_id, &current_inode);
        if (status != VFS_OK) {
            return status;
        }

        uint32_t next_inode_id = 0U;
        status = dfs_find_in_directory(ctx, &current_inode, component, &next_inode_id);
        if (status != VFS_OK) {
            return status;
        }

        current_inode_id = next_inode_id;
        cursor += len;
        if (*cursor == '/') {
            cursor++;
        }
    }

    *out_inode_id = current_inode_id;
    return VFS_OK;
}

static VfsStatus dfs_mount(const BlockDevice *device, bool read_only, void **out_fs_ctx) {
    if (device == NULL || out_fs_ctx == NULL || device->sector_size != 512U) {
        return VFS_ERR_INVALID_ARG;
    }

    uint64_t device_blocks = device->sector_count / DFS_SECTORS_PER_BLOCK;
    if (device_blocks < 8ULL) {
        return VFS_ERR_CORRUPT_FS;
    }

    DfsContext *ctx = (DfsContext *)kmalloc(sizeof(DfsContext));
    if (ctx == NULL) {
        return VFS_ERR_NO_MEMORY;
    }
    memzero(ctx, sizeof(*ctx));
    ctx->device = device;
    ctx->read_only = read_only;
    ctx->scratch_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (ctx->scratch_block == NULL) {
        kfree(ctx);
        return VFS_ERR_NO_MEMORY;
    }

    uint64_t sb_lba = (uint64_t)DFS_SUPERBLOCK_BLOCK * (uint64_t)DFS_SECTORS_PER_BLOCK;
    if (block_device_read(device, sb_lba, DFS_SECTORS_PER_BLOCK, &ctx->sb) != DRIVER_STATUS_OK) {
        kfree(ctx->scratch_block);
        kfree(ctx);
        return VFS_ERR_IO;
    }

    uint32_t expected_checksum = dfs_compute_superblock_checksum(&ctx->sb);
    if (ctx->sb.magic != DFS_MAGIC ||
        memcmp(ctx->sb.signature, DFS_SIGNATURE, sizeof(DFS_SIGNATURE) - 1U) != 0 ||
        ctx->sb.version != DFS_FORMAT_VERSION ||
        ctx->sb.block_size != DFS_BLOCK_SIZE ||
        ctx->sb.total_blocks > device_blocks ||
        ctx->sb.bitmap_start_block <= DFS_SUPERBLOCK_BLOCK ||
        ctx->sb.bitmap_block_count == 0U ||
        ctx->sb.inode_table_start_block < (ctx->sb.bitmap_start_block + ctx->sb.bitmap_block_count) ||
        ctx->sb.inode_table_block_count == 0U ||
        ctx->sb.data_start_block < (ctx->sb.inode_table_start_block + ctx->sb.inode_table_block_count) ||
        ctx->sb.data_start_block >= ctx->sb.total_blocks ||
        ctx->sb.inode_count == 0U ||
        ctx->sb.inode_count > (ctx->sb.inode_table_block_count * (uint32_t)DFS_INODES_PER_BLOCK) ||
        ctx->sb.root_inode != DFS_ROOT_INODE_ID ||
        ctx->sb.checksum != expected_checksum) {
        kfree(ctx->scratch_block);
        kfree(ctx);
        return VFS_ERR_CORRUPT_FS;
    }

    DfsInode root_inode;
    VfsStatus root_status = dfs_read_inode(ctx, ctx->sb.root_inode, &root_inode);
    if (root_status != VFS_OK || root_inode.type != DFS_NODE_DIRECTORY) {
        kfree(ctx->scratch_block);
        kfree(ctx);
        return VFS_ERR_CORRUPT_FS;
    }

    *out_fs_ctx = ctx;
    return VFS_OK;
}

static void dfs_unmount(void *fs_ctx) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL) {
        return;
    }
    if (ctx->scratch_block != NULL) {
        kfree(ctx->scratch_block);
    }
    kfree(ctx);
}

static VfsStatus dfs_lookup(void *fs_ctx, const char *path, VfsNodeInfo *out_info) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL || path == NULL || out_info == NULL) {
        return VFS_ERR_INVALID_ARG;
    }

    uint32_t inode_id = 0U;
    VfsStatus status = dfs_resolve_path(ctx, path, false, &inode_id, NULL);
    if (status != VFS_OK) {
        return status;
    }

    DfsInode inode;
    status = dfs_read_inode(ctx, inode_id, &inode);
    if (status != VFS_OK) {
        return status;
    }

    out_info->inode_id = (uint64_t)inode.inode_id;
    out_info->type = convert_inode_type(inode.type);
    out_info->size_bytes = inode.size_bytes;
    out_info->permissions = inode.permissions;
    return VFS_OK;
}

static VfsStatus dfs_read_file_op(void *fs_ctx,
                                  uint64_t inode_id,
                                  uint64_t offset,
                                  void *buffer,
                                  size_t byte_count,
                                  size_t *out_bytes_read) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL || buffer == NULL || out_bytes_read == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    *out_bytes_read = 0U;

    DfsInode inode;
    VfsStatus status = dfs_read_inode(ctx, (uint32_t)inode_id, &inode);
    if (status != VFS_OK) {
        return status;
    }
    if (inode.type != DFS_NODE_FILE) {
        return VFS_ERR_IS_A_DIRECTORY;
    }
    if (offset >= inode.size_bytes) {
        return VFS_OK;
    }

    uint64_t available = inode.size_bytes - offset;
    size_t to_read = (available < (uint64_t)byte_count) ? (size_t)available : byte_count;
    uint8_t *dst = (uint8_t *)buffer;

    uint8_t *io_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (io_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    size_t copied = 0U;
    while (copied < to_read) {
        uint64_t pos = offset + (uint64_t)copied;
        uint32_t logical_blk = (uint32_t)(pos / DFS_BLOCK_SIZE);
        size_t in_blk_offset = (size_t)(pos % DFS_BLOCK_SIZE);
        size_t chunk = DFS_BLOCK_SIZE - in_blk_offset;
        if (chunk > (to_read - copied)) {
            chunk = to_read - copied;
        }

        uint32_t disk_blk = 0U;
        bool dirty = false;
        status = dfs_get_block_for_inode(ctx, &inode, logical_blk, false, &disk_blk, &dirty);
        if (status != VFS_OK) {
            kfree(io_block);
            return status;
        }

        if (disk_blk == 0U) {
            memzero(dst + copied, chunk);
        } else {
            status = dfs_read_block(ctx, disk_blk, io_block);
            if (status != VFS_OK) {
                kfree(io_block);
                return status;
            }
            memcpy(dst + copied, io_block + in_blk_offset, chunk);
        }

        copied += chunk;
    }

    kfree(io_block);
    *out_bytes_read = copied;
    return VFS_OK;
}

static VfsStatus dfs_write_file_op(void *fs_ctx,
                                   uint64_t inode_id,
                                   uint64_t offset,
                                   const void *buffer,
                                   size_t byte_count,
                                   size_t *out_bytes_written) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL || buffer == NULL || out_bytes_written == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    *out_bytes_written = 0U;
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }

    uint64_t max_file_bytes = (uint64_t)DFS_MAX_FILE_BLOCKS * (uint64_t)DFS_BLOCK_SIZE;
    if (offset >= max_file_bytes || (uint64_t)byte_count > (max_file_bytes - offset)) {
        return VFS_ERR_NO_SPACE;
    }

    DfsInode inode;
    VfsStatus status = dfs_read_inode(ctx, (uint32_t)inode_id, &inode);
    if (status != VFS_OK) {
        return status;
    }
    if (inode.type != DFS_NODE_FILE) {
        return VFS_ERR_IS_A_DIRECTORY;
    }

    uint8_t *io_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (io_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    const uint8_t *src = (const uint8_t *)buffer;
    size_t written = 0U;
    bool inode_dirty = false;

    while (written < byte_count) {
        uint64_t pos = offset + (uint64_t)written;
        uint32_t logical_blk = (uint32_t)(pos / DFS_BLOCK_SIZE);
        size_t in_blk_offset = (size_t)(pos % DFS_BLOCK_SIZE);
        size_t chunk = DFS_BLOCK_SIZE - in_blk_offset;
        if (chunk > (byte_count - written)) {
            chunk = byte_count - written;
        }

        uint32_t disk_blk = 0U;
        status = dfs_get_block_for_inode(ctx, &inode, logical_blk, true, &disk_blk, &inode_dirty);
        if (status != VFS_OK) {
            if (inode_dirty) {
                (void)dfs_write_inode(ctx, inode.inode_id, &inode);
            }
            kfree(io_block);
            return status;
        }

        if (in_blk_offset != 0U || chunk < DFS_BLOCK_SIZE) {
            status = dfs_read_block(ctx, disk_blk, io_block);
            if (status != VFS_OK) {
                kfree(io_block);
                return status;
            }
        }

        memcpy(io_block + in_blk_offset, src + written, chunk);
        status = dfs_write_block(ctx, disk_blk, io_block);
        if (status != VFS_OK) {
            kfree(io_block);
            return status;
        }

        written += chunk;
    }

    kfree(io_block);

    uint64_t new_end = offset + (uint64_t)written;
    if (new_end > inode.size_bytes) {
        inode.size_bytes = new_end;
        inode_dirty = true;
    }
    inode.modified_tick = timer_get_ticks();
    inode_dirty = true;

    if (inode_dirty) {
        status = dfs_write_inode(ctx, inode.inode_id, &inode);
        if (status != VFS_OK) {
            return status;
        }
    }

    *out_bytes_written = written;
    return VFS_OK;
}

static VfsStatus dfs_free_inode_blocks(DfsContext *ctx, DfsInode *inode) {
    for (uint32_t i = 0U; i < DFS_DIRECT_BLOCK_COUNT; i++) {
        if (inode->direct_blocks[i] != 0U) {
            VfsStatus status = dfs_free_block(ctx, inode->direct_blocks[i]);
            if (status != VFS_OK) {
                return status;
            }
            inode->direct_blocks[i] = 0U;
        }
    }

    if (inode->indirect_block != 0U) {
        uint32_t *indirect_table = (uint32_t *)kmalloc(DFS_BLOCK_SIZE);
        if (indirect_table == NULL) {
            return VFS_ERR_NO_MEMORY;
        }

        VfsStatus status = dfs_read_block(ctx, inode->indirect_block, indirect_table);
        if (status != VFS_OK) {
            kfree(indirect_table);
            return status;
        }

        for (size_t i = 0U; i < DFS_INDIRECT_POINTERS; i++) {
            if (indirect_table[i] != 0U) {
                status = dfs_free_block(ctx, indirect_table[i]);
                if (status != VFS_OK) {
                    kfree(indirect_table);
                    return status;
                }
            }
        }

        kfree(indirect_table);
        status = dfs_free_block(ctx, inode->indirect_block);
        if (status != VFS_OK) {
            return status;
        }
        inode->indirect_block = 0U;
    }

    return VFS_OK;
}

static VfsStatus dfs_truncate_file_op(void *fs_ctx, uint64_t inode_id, uint64_t new_size) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL || new_size != 0ULL) {
        return VFS_ERR_INVALID_ARG;
    }
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }

    DfsInode inode;
    VfsStatus status = dfs_read_inode(ctx, (uint32_t)inode_id, &inode);
    if (status != VFS_OK) {
        return status;
    }
    if (inode.type != DFS_NODE_FILE) {
        return VFS_ERR_IS_A_DIRECTORY;
    }

    status = dfs_free_inode_blocks(ctx, &inode);
    if (status != VFS_OK) {
        return status;
    }

    inode.size_bytes = 0ULL;
    inode.modified_tick = timer_get_ticks();
    return dfs_write_inode(ctx, inode.inode_id, &inode);
}

static VfsStatus dfs_add_directory_entry(DfsContext *ctx,
                                         DfsInode *dir_inode,
                                         uint32_t child_inode_id,
                                         uint8_t child_type,
                                         const char *name) {
    uint64_t total_slots = dir_inode->size_bytes / sizeof(DfsDirEntry);
    uint64_t slot = 0ULL;
    uint32_t logical_blk = 0U;

    uint8_t *dir_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (dir_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    while (slot < total_slots) {
        uint32_t disk_blk = 0U;
        bool dirty = false;
        VfsStatus status = dfs_get_block_for_inode(ctx, dir_inode, logical_blk, false, &disk_blk, &dirty);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }
        if (disk_blk == 0U) {
            break;
        }

        status = dfs_read_block(ctx, disk_blk, dir_block);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }

        DfsDirEntry *entries = (DfsDirEntry *)(void *)dir_block;
        for (size_t i = 0U; i < DFS_DIR_ENTRIES_PER_BLOCK && slot < total_slots; i++, slot++) {
            if (entries[i].inode_id == 0U) {
                memzero(&entries[i], sizeof(DfsDirEntry));
                entries[i].inode_id = child_inode_id;
                entries[i].entry_type = child_type;
                entries[i].name_length = (uint8_t)cstr_length(name);
                (void)cstr_copy_bounded(entries[i].name, name, sizeof(entries[i].name));

                status = dfs_write_block(ctx, disk_blk, dir_block);
                kfree(dir_block);
                return status;
            }
        }
        logical_blk++;
    }

    /* Append A New Directory Block When All Existing Slots Are Occupied. */
    uint32_t new_blk = 0U;
    bool inode_dirty = false;
    VfsStatus status = dfs_get_block_for_inode(ctx, dir_inode, logical_blk, true, &new_blk, &inode_dirty);
    if (status != VFS_OK) {
        kfree(dir_block);
        return status;
    }

    memzero(dir_block, DFS_BLOCK_SIZE);
    DfsDirEntry *entries = (DfsDirEntry *)(void *)dir_block;
    entries[0].inode_id = child_inode_id;
    entries[0].entry_type = child_type;
    entries[0].name_length = (uint8_t)cstr_length(name);
    (void)cstr_copy_bounded(entries[0].name, name, sizeof(entries[0].name));

    status = dfs_write_block(ctx, new_blk, dir_block);
    kfree(dir_block);
    if (status != VFS_OK) {
        return status;
    }

    dir_inode->size_bytes += DFS_BLOCK_SIZE;
    dir_inode->modified_tick = timer_get_ticks();
    return dfs_write_inode(ctx, dir_inode->inode_id, dir_inode);
}

static VfsStatus dfs_create_node_op(void *fs_ctx,
                                    const char *path,
                                    VfsNodeType type,
                                    VfsNodeInfo *out_info) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL || path == NULL || out_info == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }

    uint32_t parent_id = 0U;
    char leaf_name[VFS_MAX_NAME_LEN + 1U];
    VfsStatus status = dfs_resolve_path(ctx, path, true, &parent_id, leaf_name);
    if (status != VFS_OK) {
        return status;
    }

    DfsInode parent_inode;
    status = dfs_read_inode(ctx, parent_id, &parent_inode);
    if (status != VFS_OK) {
        return status;
    }

    uint32_t existing_id = 0U;
    if (dfs_find_in_directory(ctx, &parent_inode, leaf_name, &existing_id) == VFS_OK) {
        return VFS_ERR_ALREADY_EXISTS;
    }

    uint32_t new_inode_id = 0U;
    status = dfs_allocate_inode(ctx, &new_inode_id);
    if (status != VFS_OK) {
        return status;
    }

    DfsInode new_inode;
    memzero(&new_inode, sizeof(new_inode));
    new_inode.inode_id = new_inode_id;
    new_inode.type = (type == VFS_NODE_DIRECTORY) ? (uint16_t)DFS_NODE_DIRECTORY : (uint16_t)DFS_NODE_FILE;
    new_inode.permissions = (uint16_t)(DFS_PERM_READ | DFS_PERM_WRITE);
    new_inode.size_bytes = 0ULL;
    new_inode.link_count = 1U;
    new_inode.parent_inode = parent_id;
    new_inode.created_tick = timer_get_ticks();
    new_inode.modified_tick = new_inode.created_tick;

    status = dfs_write_inode(ctx, new_inode_id, &new_inode);
    if (status != VFS_OK) {
        return status;
    }

    ctx->sb.free_inode_count--;
    status = dfs_sync_superblock(ctx);
    if (status != VFS_OK) {
        return status;
    }

    status = dfs_add_directory_entry(ctx,
                                     &parent_inode,
                                     new_inode_id,
                                     (uint8_t)new_inode.type,
                                     leaf_name);
    if (status != VFS_OK) {
        memzero(&new_inode, sizeof(new_inode));
        (void)dfs_write_inode(ctx, new_inode_id, &new_inode);
        ctx->sb.free_inode_count++;
        (void)dfs_sync_superblock(ctx);
        return status;
    }

    out_info->inode_id = (uint64_t)new_inode_id;
    out_info->type = type;
    out_info->size_bytes = 0ULL;
    out_info->permissions = new_inode.permissions;
    return VFS_OK;
}

static VfsStatus dfs_is_directory_empty(DfsContext *ctx, const DfsInode *dir_inode, bool *out_empty) {
    uint64_t total_slots = dir_inode->size_bytes / sizeof(DfsDirEntry);
    uint64_t slot = 0ULL;
    uint32_t logical_blk = 0U;

    uint8_t *dir_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (dir_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    DfsInode mutable_copy = *dir_inode;
    while (slot < total_slots) {
        uint32_t disk_blk = 0U;
        bool dirty = false;
        VfsStatus status = dfs_get_block_for_inode(ctx, &mutable_copy, logical_blk, false, &disk_blk, &dirty);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }
        if (disk_blk == 0U) {
            break;
        }

        status = dfs_read_block(ctx, disk_blk, dir_block);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }

        const DfsDirEntry *entries = (const DfsDirEntry *)(const void *)dir_block;
        for (size_t i = 0U; i < DFS_DIR_ENTRIES_PER_BLOCK && slot < total_slots; i++, slot++) {
            if (entries[i].inode_id != 0U) {
                *out_empty = false;
                kfree(dir_block);
                return VFS_OK;
            }
        }
        logical_blk++;
    }

    kfree(dir_block);
    *out_empty = true;
    return VFS_OK;
}

static VfsStatus dfs_remove_directory_entry(DfsContext *ctx, DfsInode *dir_inode, const char *name) {
    uint64_t total_slots = dir_inode->size_bytes / sizeof(DfsDirEntry);
    uint64_t slot = 0ULL;
    uint32_t logical_blk = 0U;

    uint8_t *dir_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (dir_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    while (slot < total_slots) {
        uint32_t disk_blk = 0U;
        bool dirty = false;
        VfsStatus status = dfs_get_block_for_inode(ctx, dir_inode, logical_blk, false, &disk_blk, &dirty);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }
        if (disk_blk == 0U) {
            break;
        }

        status = dfs_read_block(ctx, disk_blk, dir_block);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }

        DfsDirEntry *entries = (DfsDirEntry *)(void *)dir_block;
        for (size_t i = 0U; i < DFS_DIR_ENTRIES_PER_BLOCK && slot < total_slots; i++, slot++) {
            if (entries[i].inode_id != 0U && cstr_compare(entries[i].name, name) == 0) {
                memzero(&entries[i], sizeof(DfsDirEntry));
                status = dfs_write_block(ctx, disk_blk, dir_block);
                kfree(dir_block);
                return status;
            }
        }
        logical_blk++;
    }

    kfree(dir_block);
    return VFS_ERR_NOT_FOUND;
}

static VfsStatus dfs_remove_node_op(void *fs_ctx, const char *path) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL || path == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    if (ctx->read_only) {
        return VFS_ERR_READ_ONLY;
    }

    uint32_t parent_id = 0U;
    char leaf_name[VFS_MAX_NAME_LEN + 1U];
    VfsStatus status = dfs_resolve_path(ctx, path, true, &parent_id, leaf_name);
    if (status != VFS_OK) {
        return status;
    }

    DfsInode parent_inode;
    status = dfs_read_inode(ctx, parent_id, &parent_inode);
    if (status != VFS_OK) {
        return status;
    }

    uint32_t target_id = 0U;
    status = dfs_find_in_directory(ctx, &parent_inode, leaf_name, &target_id);
    if (status != VFS_OK) {
        return status;
    }

    DfsInode target_inode;
    status = dfs_read_inode(ctx, target_id, &target_inode);
    if (status != VFS_OK) {
        return status;
    }

    if (target_inode.type == DFS_NODE_DIRECTORY) {
        bool is_empty = false;
        status = dfs_is_directory_empty(ctx, &target_inode, &is_empty);
        if (status != VFS_OK) {
            return status;
        }
        if (!is_empty) {
            return VFS_ERR_NOT_EMPTY;
        }
    }

    status = dfs_remove_directory_entry(ctx, &parent_inode, leaf_name);
    if (status != VFS_OK) {
        return status;
    }

    status = dfs_free_inode_blocks(ctx, &target_inode);
    if (status != VFS_OK) {
        return status;
    }

    memzero(&target_inode, sizeof(target_inode));
    target_inode.type = DFS_NODE_FREE;
    status = dfs_write_inode(ctx, target_id, &target_inode);
    if (status != VFS_OK) {
        return status;
    }

    ctx->sb.free_inode_count++;
    return dfs_sync_superblock(ctx);
}

static VfsStatus dfs_list_dir_op(void *fs_ctx,
                                 uint64_t dir_inode_id,
                                 VfsDirEntryInfo *entries_out,
                                 size_t max_entries,
                                 size_t *out_count) {
    DfsContext *ctx = (DfsContext *)fs_ctx;
    if (ctx == NULL || out_count == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    *out_count = 0U;

    DfsInode dir_inode;
    VfsStatus status = dfs_read_inode(ctx, (uint32_t)dir_inode_id, &dir_inode);
    if (status != VFS_OK) {
        return status;
    }
    if (dir_inode.type != DFS_NODE_DIRECTORY) {
        return VFS_ERR_NOT_A_DIRECTORY;
    }

    uint64_t total_slots = dir_inode.size_bytes / sizeof(DfsDirEntry);
    uint64_t slot = 0ULL;
    uint32_t logical_blk = 0U;

    uint8_t *dir_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (dir_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }

    while (slot < total_slots) {
        uint32_t disk_blk = 0U;
        bool dirty = false;
        status = dfs_get_block_for_inode(ctx, &dir_inode, logical_blk, false, &disk_blk, &dirty);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }
        if (disk_blk == 0U) {
            break;
        }

        status = dfs_read_block(ctx, disk_blk, dir_block);
        if (status != VFS_OK) {
            kfree(dir_block);
            return status;
        }

        const DfsDirEntry *entries = (const DfsDirEntry *)(const void *)dir_block;
        for (size_t i = 0U; i < DFS_DIR_ENTRIES_PER_BLOCK && slot < total_slots; i++, slot++) {
            if (entries[i].inode_id != 0U) {
                if (*out_count >= max_entries) {
                    kfree(dir_block);
                    return VFS_OK;
                }
                if (entries_out != NULL) {
                    VfsDirEntryInfo *dst = &entries_out[*out_count];
                    dst->inode_id = (uint64_t)entries[i].inode_id;
                    dst->type = convert_inode_type((uint16_t)entries[i].entry_type);
                    (void)cstr_copy_bounded(dst->name, entries[i].name, sizeof(dst->name));
                }
                (*out_count)++;
            }
        }
        logical_blk++;
    }

    kfree(dir_block);
    return VFS_OK;
}

VfsStatus dfs_format(const BlockDevice *device, uint32_t requested_inodes) {
    if (device == NULL || device->sector_size != 512U) {
        return VFS_ERR_INVALID_ARG;
    }

    uint64_t total_blocks_u64 = device->sector_count / DFS_SECTORS_PER_BLOCK;
    if (total_blocks_u64 < 16ULL || total_blocks_u64 > 0xFFFFFFFFULL) {
        return VFS_ERR_NO_SPACE;
    }

    uint32_t total_blocks = (uint32_t)total_blocks_u64;
    uint32_t inode_count = (requested_inodes == 0U) ? 256U : requested_inodes;
    uint32_t inode_blocks = (inode_count + (uint32_t)DFS_INODES_PER_BLOCK - 1U) / (uint32_t)DFS_INODES_PER_BLOCK;
    inode_count = inode_blocks * (uint32_t)DFS_INODES_PER_BLOCK;

    uint32_t bits_per_block = DFS_BLOCK_SIZE * 8U;
    uint32_t bitmap_blocks = (total_blocks + bits_per_block - 1U) / bits_per_block;
    uint32_t data_start = 2U + bitmap_blocks + inode_blocks;

    if (data_start >= total_blocks) {
        return VFS_ERR_NO_SPACE;
    }

    uint8_t *zero_block = (uint8_t *)kmalloc(DFS_BLOCK_SIZE);
    if (zero_block == NULL) {
        return VFS_ERR_NO_MEMORY;
    }
    memzero(zero_block, DFS_BLOCK_SIZE);

    for (uint32_t b = 1U; b < data_start; b++) {
        uint64_t lba = (uint64_t)b * (uint64_t)DFS_SECTORS_PER_BLOCK;
        if (block_device_write(device, lba, DFS_SECTORS_PER_BLOCK, zero_block) != DRIVER_STATUS_OK) {
            kfree(zero_block);
            return VFS_ERR_IO;
        }
    }

    /* Mark Metadata Blocks (0..data_start-1) Occupied In Bitmap. */
    for (uint32_t bm = 0U; bm < bitmap_blocks; bm++) {
        memzero(zero_block, DFS_BLOCK_SIZE);
        for (uint32_t bit = 0U; bit < bits_per_block; bit++) {
            uint32_t block_idx = (bm * bits_per_block) + bit;
            if (block_idx < data_start || block_idx >= total_blocks) {
                zero_block[bit / 8U] |= (uint8_t)(1U << (bit % 8U));
            }
        }
        uint64_t lba = (uint64_t)(2U + bm) * (uint64_t)DFS_SECTORS_PER_BLOCK;
        if (block_device_write(device, lba, DFS_SECTORS_PER_BLOCK, zero_block) != DRIVER_STATUS_OK) {
            kfree(zero_block);
            return VFS_ERR_IO;
        }
    }

    /* Initialize Root Directory Inode (ID 1). */
    memzero(zero_block, DFS_BLOCK_SIZE);
    DfsInode *inodes = (DfsInode *)(void *)zero_block;
    inodes[0].inode_id = DFS_ROOT_INODE_ID;
    inodes[0].type = (uint16_t)DFS_NODE_DIRECTORY;
    inodes[0].permissions = (uint16_t)(DFS_PERM_READ | DFS_PERM_WRITE | DFS_PERM_EXEC);
    inodes[0].link_count = 1U;
    inodes[0].parent_inode = DFS_ROOT_INODE_ID;

    uint64_t root_inode_lba = (uint64_t)(2U + bitmap_blocks) * (uint64_t)DFS_SECTORS_PER_BLOCK;
    if (block_device_write(device, root_inode_lba, DFS_SECTORS_PER_BLOCK, zero_block) != DRIVER_STATUS_OK) {
        kfree(zero_block);
        return VFS_ERR_IO;
    }

    DfsSuperblock *sb = (DfsSuperblock *)(void *)zero_block;
    memzero(sb, sizeof(*sb));
    sb->magic = DFS_MAGIC;
    (void)cstr_copy_bounded(sb->signature, DFS_SIGNATURE, sizeof(sb->signature));
    sb->version = DFS_FORMAT_VERSION;
    sb->block_size = DFS_BLOCK_SIZE;
    sb->total_blocks = total_blocks;
    sb->bitmap_start_block = 2U;
    sb->bitmap_block_count = bitmap_blocks;
    sb->inode_table_start_block = 2U + bitmap_blocks;
    sb->inode_table_block_count = inode_blocks;
    sb->inode_count = inode_count;
    sb->data_start_block = data_start;
    sb->root_inode = DFS_ROOT_INODE_ID;
    sb->free_block_count = total_blocks - data_start;
    sb->free_inode_count = inode_count - 1U;
    sb->checksum = dfs_compute_superblock_checksum(sb);

    uint64_t sb_lba = (uint64_t)DFS_SUPERBLOCK_BLOCK * (uint64_t)DFS_SECTORS_PER_BLOCK;
    DriverStatus w_status = block_device_write(device, sb_lba, DFS_SECTORS_PER_BLOCK, sb);
    kfree(zero_block);
    return (w_status == DRIVER_STATUS_OK) ? VFS_OK : VFS_ERR_IO;
}

static const FileSystemDriver g_dfs_driver = {
    .name = "Durgonix File System (DFS V1)",
    .mount = dfs_mount,
    .unmount = dfs_unmount,
    .lookup = dfs_lookup,
    .read_file = dfs_read_file_op,
    .write_file = dfs_write_file_op,
    .truncate_file = dfs_truncate_file_op,
    .create_node = dfs_create_node_op,
    .remove_node = dfs_remove_node_op,
    .list_dir = dfs_list_dir_op
};

const FileSystemDriver *dfs_get_driver(void) {
    return &g_dfs_driver;
}
