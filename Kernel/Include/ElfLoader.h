#ifndef DOS_KERNEL_ELF_LOADER_H
#define DOS_KERNEL_ELF_LOADER_H

#include "VirtualMemoryManager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Allow Up To 12 MiB Per User Image (Supports Full 1080p Desktop Backbuffer). */
#define ELF_MAX_MAPPED_FRAMES 3072U

typedef struct ElfLoadResult {
    uint64_t entry_point;
    uint64_t *mapped_frames;
    size_t mapped_frame_count;
} ElfLoadResult;

bool elf64_load_user_image(AddressSpace *target_space,
                           const void *elf_data,
                           size_t elf_size,
                           ElfLoadResult *out_result);
void elf64_release_loaded_frames(ElfLoadResult *result);

#endif
