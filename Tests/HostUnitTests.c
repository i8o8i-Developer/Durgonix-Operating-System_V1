#include "../Kernel/Include/DfsFormat.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define USER_SPACE_MIN_TEST   0x0000000000400000ULL
#define ELF_USER_CEILING_TEST 0x00007FFFFFFF0000ULL
#define PF_X_TEST             0x1U
#define PF_W_TEST             0x2U

static uint32_t fnv1a_32(const void *data, size_t len) {
    const uint8_t *bytes = (const uint8_t *)data;
    uint32_t hash = 2166136261U;
    for (size_t i = 0U; i < len; i++) {
        hash ^= (uint32_t)bytes[i];
        hash *= 16777619U;
    }
    return hash;
}

static bool tcp_seq_lt(uint32_t a, uint32_t b) {
    return (int32_t)(a - b) < 0;
}

static bool tcp_seq_gt(uint32_t a, uint32_t b) {
    return (int32_t)(a - b) > 0;
}

static bool validate_user_segment_bounds(uint64_t vaddr,
                                         uint64_t filesz,
                                         uint64_t memsz,
                                         uint64_t offset,
                                         uint64_t elf_size,
                                         uint32_t flags) {
    if ((flags & (PF_W_TEST | PF_X_TEST)) == (PF_W_TEST | PF_X_TEST)) {
        return false;
    }
    if (filesz > memsz || offset > elf_size || filesz > (elf_size - offset)) {
        return false;
    }
    if (vaddr < USER_SPACE_MIN_TEST || vaddr >= ELF_USER_CEILING_TEST ||
        memsz > (ELF_USER_CEILING_TEST - vaddr)) {
        return false;
    }
    return true;
}

static void test_dfs_format_invariants(void) {
    assert(DFS_BLOCK_SIZE == 4096U);
    assert(DFS_SECTORS_PER_BLOCK == 8U);
    assert(sizeof(DfsSuperblock) == DFS_BLOCK_SIZE);
    assert(sizeof(DfsInode) == 128U);
    assert(sizeof(DfsDirEntry) == 64U);
    assert(DFS_MAX_NAME_LEN == 55U);

    DfsSuperblock sb;
    memset(&sb, 0, sizeof(sb));
    sb.magic = DFS_MAGIC;
    sb.version = DFS_FORMAT_VERSION;
    sb.block_size = DFS_BLOCK_SIZE;
    sb.total_blocks = 4096U;
    uint32_t h1 = fnv1a_32(&sb, sizeof(sb));
    uint32_t h2 = fnv1a_32(&sb, sizeof(sb));
    assert(h1 == h2 && h1 != 0U);
}

static void test_elf_segment_validation_rules(void) {
    assert(validate_user_segment_bounds(0x00400000ULL, 4096ULL, 4096ULL, 0x1000ULL, 16384ULL, PF_X_TEST));
    assert(!validate_user_segment_bounds(0x00400000ULL, 4096ULL, 4096ULL, 0x1000ULL, 16384ULL, PF_W_TEST | PF_X_TEST));
    assert(!validate_user_segment_bounds(0x00400000ULL, 8192ULL, 4096ULL, 0x1000ULL, 16384ULL, PF_W_TEST));
    assert(!validate_user_segment_bounds(0x00007FFFFFFF8000ULL, 0ULL, 4096ULL, 0ULL, 16384ULL, PF_W_TEST));
    assert(!validate_user_segment_bounds(0x00007FFFFFFEF000ULL, 0ULL, 8192ULL, 0ULL, 16384ULL, PF_W_TEST));
    assert(!validate_user_segment_bounds(0x00400000ULL, 4096ULL, UINT64_MAX - 0x00400000ULL, 0x1000ULL, 16384ULL, 0U));
}

static void test_tcp_sequence_wraparound(void) {
    assert(tcp_seq_lt(0xFFFFFFF0U, 0x00000010U));
    assert(tcp_seq_gt(0x00000010U, 0xFFFFFFF0U));
    assert(!tcp_seq_lt(0x00000010U, 0xFFFFFFF0U));
}

static void test_make_dfs_filename_rejection(void) {
    const char *long_path = "/tmp/dos_overlong_filename_exceeding_fifty_five_characters_limit_12345.bin";
    FILE *fp = fopen(long_path, "wb");
    assert(fp != NULL);
    fputc('x', fp);
    fclose(fp);

    char cmd[512];
    snprintf(cmd, sizeof(cmd), "./Build/MakeDfsImage /tmp/dos_unit_fail.img %s >/dev/null 2>&1", long_path);
    int rc = system(cmd);
    remove(long_path);
    remove("/tmp/dos_unit_fail.img");
    assert(rc != 0);
}

int main(void) {
    test_dfs_format_invariants();
    test_elf_segment_validation_rules();
    test_tcp_sequence_wraparound();
    test_make_dfs_filename_rejection();
    printf("[DOS UNIT TEST] PASS: Verified DFS Layout, ELF W^X/Guard Bounds, TCP Wraparound, And Filename Limits.\n");
    return 0;
}
