#ifndef DOS_KERNEL_VFS_H
#define DOS_KERNEL_VFS_H

#include "BlockDevice.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VFS_MAX_PATH_LEN    256U
#define VFS_MAX_NAME_LEN    55U
#define VFS_MAX_OPEN_FILES  32U

typedef enum VfsStatus {
    VFS_OK = 0,
    VFS_ERR_INVALID_ARG = 1,
    VFS_ERR_INVALID_PATH = 2,
    VFS_ERR_NOT_MOUNTED = 3,
    VFS_ERR_NOT_FOUND = 4,
    VFS_ERR_ALREADY_EXISTS = 5,
    VFS_ERR_NOT_A_DIRECTORY = 6,
    VFS_ERR_IS_A_DIRECTORY = 7,
    VFS_ERR_NOT_EMPTY = 8,
    VFS_ERR_READ_ONLY = 9,
    VFS_ERR_NO_SPACE = 10,
    VFS_ERR_IO = 11,
    VFS_ERR_CORRUPT_FS = 12,
    VFS_ERR_TOO_MANY_OPEN = 13,
    VFS_ERR_NO_MEMORY = 14
} VfsStatus;

typedef enum VfsNodeType {
    VFS_NODE_UNKNOWN = 0,
    VFS_NODE_FILE = 1,
    VFS_NODE_DIRECTORY = 2
} VfsNodeType;

typedef enum VfsOpenFlags {
    VFS_OPEN_READ     = (1U << 0),
    VFS_OPEN_WRITE    = (1U << 1),
    VFS_OPEN_CREATE   = (1U << 2),
    VFS_OPEN_TRUNCATE = (1U << 3)
} VfsOpenFlags;

typedef struct VfsNodeInfo {
    uint64_t inode_id;
    VfsNodeType type;
    uint64_t size_bytes;
    uint16_t permissions;
} VfsNodeInfo;

typedef struct VfsDirEntryInfo {
    uint64_t inode_id;
    VfsNodeType type;
    char name[VFS_MAX_NAME_LEN + 1U];
} VfsDirEntryInfo;

typedef struct FileSystemDriver {
    const char *name;
    VfsStatus (*mount)(const BlockDevice *device, bool read_only, void **out_fs_ctx);
    void (*unmount)(void *fs_ctx);
    VfsStatus (*lookup)(void *fs_ctx, const char *path, VfsNodeInfo *out_info);
    VfsStatus (*read_file)(void *fs_ctx,
                           uint64_t inode_id,
                           uint64_t offset,
                           void *buffer,
                           size_t byte_count,
                           size_t *out_bytes_read);
    VfsStatus (*write_file)(void *fs_ctx,
                            uint64_t inode_id,
                            uint64_t offset,
                            const void *buffer,
                            size_t byte_count,
                            size_t *out_bytes_written);
    VfsStatus (*truncate_file)(void *fs_ctx, uint64_t inode_id, uint64_t new_size);
    VfsStatus (*create_node)(void *fs_ctx,
                             const char *path,
                             VfsNodeType type,
                             VfsNodeInfo *out_info);
    VfsStatus (*remove_node)(void *fs_ctx, const char *path);
    VfsStatus (*list_dir)(void *fs_ctx,
                          uint64_t dir_inode_id,
                          VfsDirEntryInfo *entries,
                          size_t max_entries,
                          size_t *out_count);
} FileSystemDriver;

typedef struct VfsFileHandle {
    bool in_use;
    uint64_t inode_id;
    VfsNodeType type;
    uint64_t offset;
    uint32_t open_flags;
} VfsFileHandle;

const char *vfs_status_to_string(VfsStatus status);
void vfs_initialize(void);
VfsStatus vfs_mount_root(const FileSystemDriver *driver, const BlockDevice *device, bool read_only);
void vfs_unmount_root(void);
bool vfs_is_mounted(void);
bool vfs_is_read_only(void);
VfsStatus vfs_validate_path(const char *path);

VfsStatus vfs_open(const char *path, uint32_t open_flags, VfsFileHandle **out_handle);
VfsStatus vfs_read(VfsFileHandle *handle, void *buffer, size_t byte_count, size_t *out_bytes_read);
VfsStatus vfs_write(VfsFileHandle *handle, const void *buffer, size_t byte_count, size_t *out_bytes_written);
VfsStatus vfs_seek(VfsFileHandle *handle, uint64_t offset);
VfsStatus vfs_close(VfsFileHandle *handle);

VfsStatus vfs_stat(const char *path, VfsNodeInfo *out_info);
VfsStatus vfs_create_directory(const char *path);
VfsStatus vfs_remove(const char *path);
VfsStatus vfs_list_directory(const char *path,
                             VfsDirEntryInfo *entries,
                             size_t max_entries,
                             size_t *out_count);

#endif
