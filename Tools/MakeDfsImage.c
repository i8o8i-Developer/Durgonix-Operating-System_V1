#include "../Kernel/Include/DfsFormat.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IMAGE_TOTAL_BLOCKS 4096U
#define IMAGE_INODE_COUNT  256U

typedef struct HostDfsImage {
    uint8_t *blocks;
    uint32_t total_blocks;
    DfsSuperblock *sb;
} HostDfsImage;

static uint8_t *get_block_ptr(HostDfsImage *img, uint32_t block_idx) {
    return img->blocks + ((size_t)block_idx * DFS_BLOCK_SIZE);
}

static DfsInode *get_inode_ptr(HostDfsImage *img, uint32_t inode_id) {
    uint32_t zero_idx = inode_id - 1U;
    uint32_t blk_offset = zero_idx / (uint32_t)DFS_INODES_PER_BLOCK;
    uint32_t slot = zero_idx % (uint32_t)DFS_INODES_PER_BLOCK;
    DfsInode *table = (DfsInode *)(void *)get_block_ptr(img, img->sb->inode_table_start_block + blk_offset);
    return &table[slot];
}

static void mark_block_used(HostDfsImage *img, uint32_t block_idx) {
    uint32_t bm_blk = block_idx / (DFS_BLOCK_SIZE * 8U);
    uint32_t bit = block_idx % (DFS_BLOCK_SIZE * 8U);
    uint8_t *bm = get_block_ptr(img, img->sb->bitmap_start_block + bm_blk);
    bm[bit / 8U] |= (uint8_t)(1U << (bit % 8U));
}

static uint32_t alloc_data_block(HostDfsImage *img) {
    for (uint32_t b = img->sb->data_start_block; b < img->total_blocks; b++) {
        uint32_t bm_blk = b / (DFS_BLOCK_SIZE * 8U);
        uint32_t bit = b % (DFS_BLOCK_SIZE * 8U);
        uint8_t *bm = get_block_ptr(img, img->sb->bitmap_start_block + bm_blk);
        if ((bm[bit / 8U] & (uint8_t)(1U << (bit % 8U))) == 0U) {
            mark_block_used(img, b);
            img->sb->free_block_count--;
            return b;
        }
    }
    fprintf(stderr, "[DOS TOOL] Out Of Space In Host DFS Image\n");
    exit(1);
}

static uint32_t alloc_inode(HostDfsImage *img) {
    for (uint32_t id = 1U; id <= img->sb->inode_count; id++) {
        DfsInode *inode = get_inode_ptr(img, id);
        if (inode->type == DFS_NODE_FREE) {
            img->sb->free_inode_count--;
            return id;
        }
    }
    fprintf(stderr, "[DOS TOOL] Out Of Inodes In Host DFS Image\n");
    exit(1);
}

static void add_dir_entry(HostDfsImage *img, uint32_t dir_inode_id, uint32_t child_id, uint8_t child_type, const char *name) {
    size_t name_len = strlen(name);
    if (name_len == 0U || name_len > DFS_MAX_NAME_LEN) {
        fprintf(stderr, "[DOS TOOL] Invalid Filename Length (%zu > %u): %s\n", name_len, DFS_MAX_NAME_LEN, name);
        exit(1);
    }

    DfsInode *dir = get_inode_ptr(img, dir_inode_id);
    if (dir->direct_blocks[0] == 0U) {
        dir->direct_blocks[0] = alloc_data_block(img);
        dir->size_bytes = DFS_BLOCK_SIZE;
    }
    DfsDirEntry *entries = (DfsDirEntry *)(void *)get_block_ptr(img, dir->direct_blocks[0]);
    for (size_t i = 0U; i < DFS_DIR_ENTRIES_PER_BLOCK; i++) {
        if (entries[i].inode_id == 0U) {
            memset(&entries[i], 0, sizeof(DfsDirEntry));
            entries[i].inode_id = child_id;
            entries[i].entry_type = child_type;
            entries[i].name_length = (uint8_t)name_len;
            memcpy(entries[i].name, name, name_len);
            return;
        }
    }
    fprintf(stderr, "[DOS TOOL] Directory Block Full In Host Tool\n");
    exit(1);
}

static uint32_t create_dir(HostDfsImage *img, uint32_t parent_id, const char *name) {
    uint32_t id = alloc_inode(img);
    DfsInode *node = get_inode_ptr(img, id);
    memset(node, 0, sizeof(*node));
    node->inode_id = id;
    node->type = DFS_NODE_DIRECTORY;
    node->permissions = DFS_PERM_READ | DFS_PERM_WRITE | DFS_PERM_EXEC;
    node->link_count = 1U;
    node->parent_inode = parent_id;
    add_dir_entry(img, parent_id, id, DFS_NODE_DIRECTORY, name);
    return id;
}

static const char *extract_basename(const char *path) {
    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    const char *best = slash;
    if (backslash != NULL && (best == NULL || backslash > best)) {
        best = backslash;
    }
    return (best != NULL) ? (best + 1) : path;
}

static void create_file_from_bytes(HostDfsImage *img,
                                   uint32_t parent_id,
                                   const char *name,
                                   const uint8_t *data,
                                   size_t len) {
    if (len > (size_t)DFS_MAX_FILE_BLOCKS * DFS_BLOCK_SIZE) {
        fprintf(stderr, "[DOS TOOL] File %s Exceeds Maximum DFS V1 File Size (%zu Bytes)\n", name, len);
        exit(1);
    }

    uint32_t id = alloc_inode(img);
    DfsInode *node = get_inode_ptr(img, id);
    memset(node, 0, sizeof(*node));
    node->inode_id = id;
    node->type = DFS_NODE_FILE;
    node->permissions = DFS_PERM_READ | DFS_PERM_WRITE | DFS_PERM_EXEC;
    node->link_count = 1U;
    node->parent_inode = parent_id;
    node->size_bytes = (uint64_t)len;

    size_t offset = 0U;
    uint32_t blk_idx = 0U;
    uint32_t *indirect_ptrs = NULL;

    while (offset < len) {
        uint32_t blk = alloc_data_block(img);
        if (blk_idx < DFS_DIRECT_BLOCK_COUNT) {
            node->direct_blocks[blk_idx] = blk;
        } else {
            if (node->indirect_block == 0U) {
                node->indirect_block = alloc_data_block(img);
                indirect_ptrs = (uint32_t *)(void *)get_block_ptr(img, node->indirect_block);
                memset(indirect_ptrs, 0, DFS_BLOCK_SIZE);
            }
            indirect_ptrs[blk_idx - DFS_DIRECT_BLOCK_COUNT] = blk;
        }
        blk_idx++;

        size_t chunk = len - offset;
        if (chunk > DFS_BLOCK_SIZE) {
            chunk = DFS_BLOCK_SIZE;
        }
        memcpy(get_block_ptr(img, blk), data + offset, chunk);
        offset += chunk;
    }

    add_dir_entry(img, parent_id, id, DFS_NODE_FILE, name);
}

static void create_text_file(HostDfsImage *img, uint32_t parent_id, const char *name, const char *text) {
    create_file_from_bytes(img, parent_id, name, (const uint8_t *)text, strlen(text));
}

static void create_file_from_host(HostDfsImage *img, uint32_t parent_id, const char *name, const char *host_path) {
    FILE *in = fopen(host_path, "rb");
    if (in == NULL) {
        fprintf(stderr, "[DOS TOOL] Failed To Open Host Input File: %s\n", host_path);
        exit(1);
    }
    if (fseek(in, 0, SEEK_END) != 0) {
        fclose(in);
        exit(1);
    }
    long raw_size = ftell(in);
    if (raw_size <= 0) {
        fclose(in);
        fprintf(stderr, "[DOS TOOL] Empty Host Input File: %s\n", host_path);
        exit(1);
    }
    rewind(in);

    size_t len = (size_t)raw_size;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (buf == NULL || fread(buf, 1U, len, in) != len) {
        free(buf);
        fclose(in);
        fprintf(stderr, "[DOS TOOL] Failed To Read Host Input File: %s\n", host_path);
        exit(1);
    }
    fclose(in);

    create_file_from_bytes(img, parent_id, name, buf, len);
    free(buf);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <OutputDiskImage> [SystemElfBinary ...]\n", argv[0]);
        return 1;
    }

    HostDfsImage img;
    img.total_blocks = IMAGE_TOTAL_BLOCKS;
    img.blocks = (uint8_t *)calloc((size_t)IMAGE_TOTAL_BLOCKS, DFS_BLOCK_SIZE);
    if (img.blocks == NULL) {
        fprintf(stderr, "[DOS TOOL] Failed To Allocate Disk Buffer\n");
        return 1;
    }

    uint32_t inode_blocks = (IMAGE_INODE_COUNT + (uint32_t)DFS_INODES_PER_BLOCK - 1U) / (uint32_t)DFS_INODES_PER_BLOCK;
    uint32_t bitmap_blocks = 1U;
    uint32_t data_start = 2U + bitmap_blocks + inode_blocks;

    img.sb = (DfsSuperblock *)(void *)get_block_ptr(&img, DFS_SUPERBLOCK_BLOCK);
    img.sb->magic = DFS_MAGIC;
    snprintf(img.sb->signature, sizeof(img.sb->signature), "%s", DFS_SIGNATURE);
    img.sb->version = DFS_FORMAT_VERSION;
    img.sb->block_size = DFS_BLOCK_SIZE;
    img.sb->total_blocks = IMAGE_TOTAL_BLOCKS;
    img.sb->bitmap_start_block = 2U;
    img.sb->bitmap_block_count = bitmap_blocks;
    img.sb->inode_table_start_block = 2U + bitmap_blocks;
    img.sb->inode_table_block_count = inode_blocks;
    img.sb->inode_count = inode_blocks * (uint32_t)DFS_INODES_PER_BLOCK;
    img.sb->data_start_block = data_start;
    img.sb->root_inode = DFS_ROOT_INODE_ID;
    img.sb->free_block_count = IMAGE_TOTAL_BLOCKS - data_start;
    img.sb->free_inode_count = img.sb->inode_count - 1U;

    for (uint32_t b = 0U; b < data_start; b++) {
        mark_block_used(&img, b);
    }

    DfsInode *root = get_inode_ptr(&img, DFS_ROOT_INODE_ID);
    root->inode_id = DFS_ROOT_INODE_ID;
    root->type = DFS_NODE_DIRECTORY;
    root->permissions = DFS_PERM_READ | DFS_PERM_WRITE | DFS_PERM_EXEC;
    root->link_count = 1U;
    root->parent_inode = DFS_ROOT_INODE_ID;

    create_text_file(&img, DFS_ROOT_INODE_ID, "Readme.txt", "Welcome To DOS V1 - Durgonix File System (DFS V1)\n");
    uint32_t user_dir = create_dir(&img, DFS_ROOT_INODE_ID, "User");
    create_text_file(&img, user_dir, "Notes.txt",
                     "Welcome To Durgonix Text Editor!\n"
                     "Click +File In Explorer Or Run 'write' / 'edit'\n"
                     "In Terminal To Save Persistent Files On DFS V1.\n");
    uint32_t sys_dir = create_dir(&img, DFS_ROOT_INODE_ID, "System");
    create_text_file(&img, sys_dir, "Version.txt", "DOS V1 DFS Format 1.0\n");

    for (int argi = 2; argi < argc; argi++) {
        const char *name = extract_basename(argv[argi]);
        create_file_from_host(&img, sys_dir, name, argv[argi]);
    }

    img.sb->checksum = dfs_compute_superblock_checksum(img.sb);

    FILE *fp = fopen(argv[1], "wb");
    if (fp == NULL) {
        fprintf(stderr, "[DOS TOOL] Failed To Open Output File: %s\n", argv[1]);
        free(img.blocks);
        return 1;
    }

    size_t written = fwrite(img.blocks, DFS_BLOCK_SIZE, IMAGE_TOTAL_BLOCKS, fp);
    fclose(fp);
    free(img.blocks);

    if (written != IMAGE_TOTAL_BLOCKS) {
        fprintf(stderr, "[DOS TOOL] Incomplete Write To %s\n", argv[1]);
        return 1;
    }

    printf("[DOS TOOL] Created Pre-Populated DFS V1 Image: %s (%u MiB)\n",
           argv[1],
           (IMAGE_TOTAL_BLOCKS * DFS_BLOCK_SIZE) / (1024U * 1024U));
    return 0;
}
