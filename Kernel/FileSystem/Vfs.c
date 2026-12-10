#include "Vfs.h"
#include "FreestandingRuntime.h"
#include "Serial.h"

#include <stddef.h>

static const FileSystemDriver *g_root_driver = NULL;
static void *g_root_fs_ctx = NULL;
static bool g_root_mounted = false;
static bool g_root_read_only = true;
static VfsFileHandle g_open_files[VFS_MAX_OPEN_FILES];

const char *vfs_status_to_string(VfsStatus status) {
    switch (status) {
        case VFS_OK:
            return "OK";
        case VFS_ERR_INVALID_ARG:
            return "Invalid Argument";
        case VFS_ERR_INVALID_PATH:
            return "Invalid Path";
        case VFS_ERR_NOT_MOUNTED:
            return "Filesystem Not Mounted";
        case VFS_ERR_NOT_FOUND:
            return "Not Found";
        case VFS_ERR_ALREADY_EXISTS:
            return "Already Exists";
        case VFS_ERR_NOT_A_DIRECTORY:
            return "Not A Directory";
        case VFS_ERR_IS_A_DIRECTORY:
            return "Is A Directory";
        case VFS_ERR_NOT_EMPTY:
            return "Directory Not Empty";
        case VFS_ERR_READ_ONLY:
            return "Read-Only Filesystem";
        case VFS_ERR_NO_SPACE:
            return "No Space Left";
        case VFS_ERR_IO:
            return "Storage I/O Error";
        case VFS_ERR_CORRUPT_FS:
            return "Corrupt Filesystem";
        case VFS_ERR_TOO_MANY_OPEN:
            return "Too Many Open Files";
        case VFS_ERR_NO_MEMORY:
            return "Out Of Memory";
        default:
            return "Unknown VFS Status";
    }
}

void vfs_initialize(void) {
    g_root_driver = NULL;
    g_root_fs_ctx = NULL;
    g_root_mounted = false;
    g_root_read_only = true;
    memzero(g_open_files, sizeof(g_open_files));
}

VfsStatus vfs_validate_path(const char *path) {
    if (path == NULL || path[0] != '/') {
        return VFS_ERR_INVALID_PATH;
    }

    size_t len = cstr_bounded_length(path, VFS_MAX_PATH_LEN);
    if (len == 0U || len >= VFS_MAX_PATH_LEN) {
        return VFS_ERR_INVALID_PATH;
    }

    if (len == 1U) {
        return VFS_OK;
    }

    /* Reject Trailing Slash On Non-Root Paths And Empty/Overlong Components. */
    if (path[len - 1U] == '/') {
        return VFS_ERR_INVALID_PATH;
    }

    size_t component_len = 0U;
    for (size_t i = 1U; i < len; i++) {
        char ch = path[i];
        if (ch == '/') {
            if (component_len == 0U || component_len > VFS_MAX_NAME_LEN) {
                return VFS_ERR_INVALID_PATH;
            }
            if (component_len == 1U && path[i - 1U] == '.') {
                return VFS_ERR_INVALID_PATH;
            }
            if (component_len == 2U && path[i - 1U] == '.' && path[i - 2U] == '.') {
                return VFS_ERR_INVALID_PATH;
            }
            component_len = 0U;
        } else {
            component_len++;
            if (component_len > VFS_MAX_NAME_LEN) {
                return VFS_ERR_INVALID_PATH;
            }
        }
    }

    if (component_len == 0U ||
        (component_len == 1U && path[len - 1U] == '.') ||
        (component_len == 2U && path[len - 1U] == '.' && path[len - 2U] == '.')) {
        return VFS_ERR_INVALID_PATH;
    }

    return VFS_OK;
}

VfsStatus vfs_mount_root(const FileSystemDriver *driver, const BlockDevice *device, bool read_only) {
    if (driver == NULL || device == NULL || driver->mount == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    if (g_root_mounted) {
        vfs_unmount_root();
    }

    void *fs_ctx = NULL;
    VfsStatus status = driver->mount(device, read_only, &fs_ctx);
    if (status != VFS_OK) {
        serial_write_string("[DOS VFS] Mount Failed (");
        serial_write_string((driver->name != NULL) ? driver->name : "Unknown");
        serial_write_string("): ");
        serial_write_line(vfs_status_to_string(status));
        return status;
    }

    g_root_driver = driver;
    g_root_fs_ctx = fs_ctx;
    g_root_mounted = true;
    g_root_read_only = read_only;
    memzero(g_open_files, sizeof(g_open_files));

    serial_write_string("[DOS VFS] Mounted Root Filesystem: ");
    serial_write_string((driver->name != NULL) ? driver->name : "Unknown");
    serial_write_line(read_only ? " (Read-Only)" : " (Read-Write)");
    return VFS_OK;
}

void vfs_unmount_root(void) {
    if (!g_root_mounted) {
        return;
    }
    if (g_root_driver != NULL && g_root_driver->unmount != NULL) {
        g_root_driver->unmount(g_root_fs_ctx);
    }
    g_root_driver = NULL;
    g_root_fs_ctx = NULL;
    g_root_mounted = false;
    g_root_read_only = true;
    memzero(g_open_files, sizeof(g_open_files));
}

bool vfs_is_mounted(void) {
    return g_root_mounted;
}

bool vfs_is_read_only(void) {
    return g_root_read_only;
}

static VfsFileHandle *allocate_file_handle(void) {
    for (size_t i = 0U; i < VFS_MAX_OPEN_FILES; i++) {
        if (!g_open_files[i].in_use) {
            memzero(&g_open_files[i], sizeof(g_open_files[i]));
            g_open_files[i].in_use = true;
            return &g_open_files[i];
        }
    }
    return NULL;
}

static bool validate_handle(const VfsFileHandle *handle) {
    if (handle == NULL || !handle->in_use) {
        return false;
    }
    uintptr_t addr = (uintptr_t)handle;
    uintptr_t start = (uintptr_t)&g_open_files[0];
    uintptr_t end = (uintptr_t)&g_open_files[VFS_MAX_OPEN_FILES];
    return (addr >= start && addr < end);
}

VfsStatus vfs_open(const char *path, uint32_t open_flags, VfsFileHandle **out_handle) {
    if (out_handle == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    *out_handle = NULL;

    if (!g_root_mounted || g_root_driver == NULL || g_root_driver->lookup == NULL) {
        return VFS_ERR_NOT_MOUNTED;
    }

    VfsStatus path_status = vfs_validate_path(path);
    if (path_status != VFS_OK) {
        return path_status;
    }

    bool wants_write = (open_flags & (VFS_OPEN_WRITE | VFS_OPEN_CREATE | VFS_OPEN_TRUNCATE)) != 0U;
    if (g_root_read_only && wants_write) {
        return VFS_ERR_READ_ONLY;
    }

    VfsNodeInfo info;
    VfsStatus status = g_root_driver->lookup(g_root_fs_ctx, path, &info);
    if (status == VFS_ERR_NOT_FOUND && (open_flags & VFS_OPEN_CREATE) != 0U) {
        if (g_root_driver->create_node == NULL) {
            return VFS_ERR_READ_ONLY;
        }
        status = g_root_driver->create_node(g_root_fs_ctx, path, VFS_NODE_FILE, &info);
    }
    if (status != VFS_OK) {
        return status;
    }

    if (info.type == VFS_NODE_DIRECTORY && wants_write) {
        return VFS_ERR_IS_A_DIRECTORY;
    }

    if ((open_flags & VFS_OPEN_TRUNCATE) != 0U) {
        if (g_root_driver->truncate_file == NULL) {
            return VFS_ERR_READ_ONLY;
        }
        status = g_root_driver->truncate_file(g_root_fs_ctx, info.inode_id, 0ULL);
        if (status != VFS_OK) {
            return status;
        }
    }

    VfsFileHandle *handle = allocate_file_handle();
    if (handle == NULL) {
        return VFS_ERR_TOO_MANY_OPEN;
    }

    handle->inode_id = info.inode_id;
    handle->type = info.type;
    handle->offset = 0ULL;
    handle->open_flags = open_flags;
    *out_handle = handle;
    return VFS_OK;
}

VfsStatus vfs_read(VfsFileHandle *handle, void *buffer, size_t byte_count, size_t *out_bytes_read) {
    if (out_bytes_read != NULL) {
        *out_bytes_read = 0U;
    }
    if (!g_root_mounted || g_root_driver == NULL || g_root_driver->read_file == NULL) {
        return VFS_ERR_NOT_MOUNTED;
    }
    if (!validate_handle(handle) || buffer == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    if ((handle->open_flags & VFS_OPEN_READ) == 0U) {
        return VFS_ERR_INVALID_ARG;
    }
    if (handle->type == VFS_NODE_DIRECTORY) {
        return VFS_ERR_IS_A_DIRECTORY;
    }
    if (byte_count == 0U) {
        return VFS_OK;
    }

    size_t bytes_read = 0U;
    VfsStatus status = g_root_driver->read_file(g_root_fs_ctx,
                                                handle->inode_id,
                                                handle->offset,
                                                buffer,
                                                byte_count,
                                                &bytes_read);
    if (status == VFS_OK) {
        handle->offset += (uint64_t)bytes_read;
        if (out_bytes_read != NULL) {
            *out_bytes_read = bytes_read;
        }
    }
    return status;
}

VfsStatus vfs_write(VfsFileHandle *handle, const void *buffer, size_t byte_count, size_t *out_bytes_written) {
    if (out_bytes_written != NULL) {
        *out_bytes_written = 0U;
    }
    if (!g_root_mounted || g_root_driver == NULL) {
        return VFS_ERR_NOT_MOUNTED;
    }
    if (!validate_handle(handle) || buffer == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    if (g_root_read_only || g_root_driver->write_file == NULL) {
        return VFS_ERR_READ_ONLY;
    }
    if ((handle->open_flags & VFS_OPEN_WRITE) == 0U) {
        return VFS_ERR_INVALID_ARG;
    }
    if (handle->type == VFS_NODE_DIRECTORY) {
        return VFS_ERR_IS_A_DIRECTORY;
    }
    if (byte_count == 0U) {
        return VFS_OK;
    }

    size_t bytes_written = 0U;
    VfsStatus status = g_root_driver->write_file(g_root_fs_ctx,
                                                 handle->inode_id,
                                                 handle->offset,
                                                 buffer,
                                                 byte_count,
                                                 &bytes_written);
    if (status == VFS_OK) {
        handle->offset += (uint64_t)bytes_written;
        if (out_bytes_written != NULL) {
            *out_bytes_written = bytes_written;
        }
    }
    return status;
}

VfsStatus vfs_seek(VfsFileHandle *handle, uint64_t offset) {
    if (!g_root_mounted) {
        return VFS_ERR_NOT_MOUNTED;
    }
    if (!validate_handle(handle)) {
        return VFS_ERR_INVALID_ARG;
    }
    handle->offset = offset;
    return VFS_OK;
}

VfsStatus vfs_close(VfsFileHandle *handle) {
    if (!validate_handle(handle)) {
        return VFS_ERR_INVALID_ARG;
    }
    memzero(handle, sizeof(*handle));
    return VFS_OK;
}

VfsStatus vfs_stat(const char *path, VfsNodeInfo *out_info) {
    if (out_info == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    if (!g_root_mounted || g_root_driver == NULL || g_root_driver->lookup == NULL) {
        return VFS_ERR_NOT_MOUNTED;
    }
    VfsStatus path_status = vfs_validate_path(path);
    if (path_status != VFS_OK) {
        return path_status;
    }
    return g_root_driver->lookup(g_root_fs_ctx, path, out_info);
}

VfsStatus vfs_create_directory(const char *path) {
    if (!g_root_mounted || g_root_driver == NULL) {
        return VFS_ERR_NOT_MOUNTED;
    }
    if (g_root_read_only || g_root_driver->create_node == NULL) {
        return VFS_ERR_READ_ONLY;
    }
    VfsStatus path_status = vfs_validate_path(path);
    if (path_status != VFS_OK) {
        return path_status;
    }
    if (cstr_compare(path, "/") == 0) {
        return VFS_ERR_ALREADY_EXISTS;
    }

    VfsNodeInfo info;
    return g_root_driver->create_node(g_root_fs_ctx, path, VFS_NODE_DIRECTORY, &info);
}

VfsStatus vfs_remove(const char *path) {
    if (!g_root_mounted || g_root_driver == NULL) {
        return VFS_ERR_NOT_MOUNTED;
    }
    if (g_root_read_only || g_root_driver->remove_node == NULL) {
        return VFS_ERR_READ_ONLY;
    }
    VfsStatus path_status = vfs_validate_path(path);
    if (path_status != VFS_OK) {
        return path_status;
    }
    if (cstr_compare(path, "/") == 0) {
        return VFS_ERR_INVALID_PATH;
    }
    return g_root_driver->remove_node(g_root_fs_ctx, path);
}

VfsStatus vfs_list_directory(const char *path,
                             VfsDirEntryInfo *entries,
                             size_t max_entries,
                             size_t *out_count) {
    if (out_count == NULL) {
        return VFS_ERR_INVALID_ARG;
    }
    *out_count = 0U;

    if (!g_root_mounted || g_root_driver == NULL ||
        g_root_driver->lookup == NULL || g_root_driver->list_dir == NULL) {
        return VFS_ERR_NOT_MOUNTED;
    }
    if (entries == NULL && max_entries > 0U) {
        return VFS_ERR_INVALID_ARG;
    }

    VfsStatus path_status = vfs_validate_path(path);
    if (path_status != VFS_OK) {
        return path_status;
    }

    VfsNodeInfo dir_info;
    VfsStatus status = g_root_driver->lookup(g_root_fs_ctx, path, &dir_info);
    if (status != VFS_OK) {
        return status;
    }
    if (dir_info.type != VFS_NODE_DIRECTORY) {
        return VFS_ERR_NOT_A_DIRECTORY;
    }

    return g_root_driver->list_dir(g_root_fs_ctx, dir_info.inode_id, entries, max_entries, out_count);
}
