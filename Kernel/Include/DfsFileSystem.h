#ifndef DOS_KERNEL_DFS_FILE_SYSTEM_H
#define DOS_KERNEL_DFS_FILE_SYSTEM_H

#include "BlockDevice.h"
#include "DfsFormat.h"
#include "Vfs.h"

#include <stdint.h>

const FileSystemDriver *dfs_get_driver(void);
VfsStatus dfs_format(const BlockDevice *device, uint32_t requested_inodes);

#endif
