#include "FileSystemTest.h"
#include "BlockDevice.h"
#include "DfsFileSystem.h"
#include "FreestandingRuntime.h"
#include "KernelHeap.h"
#include "Panic.h"
#include "Serial.h"
#include "Vfs.h"

#include <stddef.h>
#include <stdint.h>

#define DFS_TEST_LARGE_FILE_BYTES 70000U

static void test_read_only_stage(const BlockDevice *disk) {
    VfsFileHandle *handle = NULL;

    /* Unmounted VFS Must Reject Operations Cleanly. */
    if (vfs_open("/Readme.txt", VFS_OPEN_READ, &handle) != VFS_ERR_NOT_MOUNTED) {
        KERNEL_PANIC("VFS Accepted Open Before Filesystem Mount");
    }

    if (vfs_mount_root(dfs_get_driver(), disk, true) != VFS_OK) {
        KERNEL_PANIC("Failed To Mount Pre-Populated DFS V1 Image Read-Only");
    }

    /* Read /Readme.txt And /System/Version.txt Through VFS. */
    if (vfs_open("/Readme.txt", VFS_OPEN_READ, &handle) != VFS_OK) {
        KERNEL_PANIC("VFS Failed To Open /Readme.txt");
    }

    char readme_buf[128];
    memzero(readme_buf, sizeof(readme_buf));
    size_t bytes_read = 0U;
    if (vfs_read(handle, readme_buf, sizeof(readme_buf) - 1U, &bytes_read) != VFS_OK ||
        bytes_read == 0U ||
        cstr_compare(readme_buf, "Welcome To DOS V1 - Durgonix File System (DFS V1)\n") != 0) {
        KERNEL_PANIC("VFS /Readme.txt Contents Mismatch");
    }
    (void)vfs_close(handle);

    if (vfs_open("/System/Version.txt", VFS_OPEN_READ, &handle) != VFS_OK) {
        KERNEL_PANIC("VFS Failed To Open /System/Version.txt");
    }
    char version_buf[64];
    memzero(version_buf, sizeof(version_buf));
    if (vfs_read(handle, version_buf, sizeof(version_buf) - 1U, &bytes_read) != VFS_OK ||
        cstr_compare(version_buf, "DOS V1 DFS Format 1.0\n") != 0) {
        KERNEL_PANIC("VFS /System/Version.txt Contents Mismatch");
    }
    (void)vfs_close(handle);

    /* Directory Listing And Invalid Path Handling (Handles Both Fresh And Reboot-Persisted Disks). */
    VfsDirEntryInfo root_entries[8];
    size_t root_count = 0U;
    if (vfs_list_directory("/", root_entries, 8U, &root_count) != VFS_OK || root_count < 2U) {
        KERNEL_PANIC("VFS Root Directory Listing Mismatch");
    }

    VfsNodeInfo stat_info;
    if (vfs_stat(NULL, &stat_info) != VFS_ERR_INVALID_PATH ||
        vfs_stat("", &stat_info) != VFS_ERR_INVALID_PATH ||
        vfs_stat("Readme.txt", &stat_info) != VFS_ERR_INVALID_PATH ||
        vfs_stat("/System/", &stat_info) != VFS_ERR_INVALID_PATH ||
        vfs_stat("/..", &stat_info) != VFS_ERR_INVALID_PATH ||
        vfs_stat("/Missing.txt", &stat_info) != VFS_ERR_NOT_FOUND ||
        vfs_stat("/Readme.txt/Child", &stat_info) != VFS_ERR_NOT_A_DIRECTORY) {
        KERNEL_PANIC("VFS Failed To Report Expected Invalid Or Missing Path Errors");
    }

    /* Read-Only Enforcement Must Reject Writes, Creates, And Removals. */
    if (vfs_open("/Blocked.txt", VFS_OPEN_WRITE | VFS_OPEN_CREATE, &handle) != VFS_ERR_READ_ONLY ||
        vfs_create_directory("/BlockedDir") != VFS_ERR_READ_ONLY ||
        vfs_remove("/Readme.txt") != VFS_ERR_READ_ONLY) {
        KERNEL_PANIC("VFS Allowed Mutation On Read-Only Mount");
    }

    serial_write_line("[DOS DFS TEST] PASS: Read-Only Mount, Lookup, Read, Listing, And Error Handling");
}

static void test_read_write_stage(const BlockDevice *disk) {
#ifdef DOS_ENABLE_DESTRUCTIVE_TESTS
    if (vfs_mount_root(dfs_get_driver(), disk, false) != VFS_OK) {
        KERNEL_PANIC("Failed To Remount DFS V1 Image Read-Write");
    }

    if (vfs_remove("/System") != VFS_ERR_NOT_EMPTY) {
        KERNEL_PANIC("DFS Allowed Removing Non-Empty Directory");
    }

    VfsStatus user_dir_status = vfs_create_directory("/User");
    if (user_dir_status != VFS_OK && user_dir_status != VFS_ERR_ALREADY_EXISTS) {
        KERNEL_PANIC("DFS Failed To Create /User Directory");
    }
    if (vfs_create_directory("/User") != VFS_ERR_ALREADY_EXISTS) {
        KERNEL_PANIC("DFS Allowed Duplicate Directory Creation");
    }

    /* Multi-Block + Single-Indirect Write (> 64 KiB) And Verification. */
    uint8_t *large_write = (uint8_t *)kmalloc(DFS_TEST_LARGE_FILE_BYTES);
    uint8_t *large_read = (uint8_t *)kmalloc(DFS_TEST_LARGE_FILE_BYTES);
    if (large_write == NULL || large_read == NULL) {
        KERNEL_PANIC("Failed To Allocate Large DFS Test Buffers");
    }

    for (size_t i = 0U; i < DFS_TEST_LARGE_FILE_BYTES; i++) {
        large_write[i] = (uint8_t)((i * 13U + 0x5AU) & 0xFFU);
    }
    memzero(large_read, DFS_TEST_LARGE_FILE_BYTES);

    VfsFileHandle *handle = NULL;
    if (vfs_open("/User/Large.bin", VFS_OPEN_READ | VFS_OPEN_WRITE | VFS_OPEN_CREATE, &handle) != VFS_OK) {
        KERNEL_PANIC("DFS Failed To Create /User/Large.bin");
    }

    size_t written = 0U;
    if (vfs_write(handle, large_write, DFS_TEST_LARGE_FILE_BYTES, &written) != VFS_OK ||
        written != DFS_TEST_LARGE_FILE_BYTES) {
        KERNEL_PANIC("DFS Multi-Block Indirect Write Failed");
    }

    if (vfs_seek(handle, 0ULL) != VFS_OK) {
        KERNEL_PANIC("VFS Seek Failed");
    }

    size_t read_back = 0U;
    if (vfs_read(handle, large_read, DFS_TEST_LARGE_FILE_BYTES, &read_back) != VFS_OK ||
        read_back != DFS_TEST_LARGE_FILE_BYTES) {
        KERNEL_PANIC("DFS Multi-Block Indirect Read Failed");
    }

    if (memcmp(large_write, large_read, DFS_TEST_LARGE_FILE_BYTES) != 0) {
        KERNEL_PANIC("DFS Multi-Block Indirect Read-Back Data Mismatch");
    }
    (void)vfs_close(handle);

    kfree(large_write);
    kfree(large_read);

    /* Truncate And Remove Verification. */
    if (vfs_open("/User/Large.bin", VFS_OPEN_READ | VFS_OPEN_WRITE | VFS_OPEN_TRUNCATE, &handle) != VFS_OK) {
        KERNEL_PANIC("DFS Failed To Truncate /User/Large.bin");
    }
    const char *short_msg = "Truncated";
    if (vfs_write(handle, short_msg, 9U, &written) != VFS_OK || written != 9U) {
        KERNEL_PANIC("DFS Write After Truncate Failed");
    }
    (void)vfs_close(handle);

    VfsNodeInfo truncated_info;
    if (vfs_stat("/User/Large.bin", &truncated_info) != VFS_OK || truncated_info.size_bytes != 9ULL) {
        KERNEL_PANIC("DFS Truncated File Size Mismatch");
    }
    if (vfs_remove("/User/Large.bin") != VFS_OK) {
        KERNEL_PANIC("DFS Failed To Remove /User/Large.bin");
    }

    /* Persistence Across Unmount + Remount Verification. */
    if (vfs_open("/User/Persist.txt", VFS_OPEN_READ | VFS_OPEN_WRITE | VFS_OPEN_CREATE, &handle) != VFS_OK) {
        KERNEL_PANIC("DFS Failed To Create /User/Persist.txt");
    }
    const char *persist_msg = "DFS V1 Persistent Storage Verified";
    size_t persist_len = cstr_length(persist_msg);
    if (vfs_write(handle, persist_msg, persist_len, &written) != VFS_OK || written != persist_len) {
        KERNEL_PANIC("DFS Failed To Write /User/Persist.txt");
    }
    (void)vfs_close(handle);

    vfs_unmount_root();

    if (vfs_mount_root(dfs_get_driver(), disk, true) != VFS_OK) {
        KERNEL_PANIC("DFS Failed To Remount Read-Only After Writes");
    }
    if (vfs_open("/User/Persist.txt", VFS_OPEN_READ, &handle) != VFS_OK) {
        KERNEL_PANIC("DFS Persisted File Missing After Remount");
    }
    char persist_read[64];
    memzero(persist_read, sizeof(persist_read));
    if (vfs_read(handle, persist_read, sizeof(persist_read) - 1U, &read_back) != VFS_OK ||
        cstr_compare(persist_read, persist_msg) != 0) {
        KERNEL_PANIC("DFS Persisted File Content Mismatch After Remount");
    }
    (void)vfs_close(handle);

    serial_write_line("[DOS DFS TEST] PASS: Read-Write Create, 70000-Byte Indirect I/O, Truncate, Remove, And Remount");
#else
    if (vfs_mount_root(dfs_get_driver(), disk, false) != VFS_OK) {
        KERNEL_PANIC("Failed To Mount DFS V1 Root Read-Write");
    }
    serial_write_line("[DOS DFS TEST] PASS: Clean Non-Destructive Read-Write Mount Verified");
#endif
}

void filesystem_run_self_tests(void) {
    const BlockDevice *disk = block_device_get_primary();
    if (disk == NULL) {
        KERNEL_PANIC("No Block Device Available For Filesystem Tests");
    }

    vfs_initialize();
    test_read_only_stage(disk);
    test_read_write_stage(disk);

    if (!heap_verify_integrity()) {
        KERNEL_PANIC("Kernel Heap Integrity Failed After Filesystem Tests");
    }
}
