#include "ElfLoader.h"
#include "FreestandingRuntime.h"
#include "KernelHeap.h"
#include "PhysicalMemoryManager.h"
#include "Syscall.h"

#include <stddef.h>

#define ELF_MAGIC0      0x7FU
#define ELF_MAGIC1      'E'
#define ELF_MAGIC2      'L'
#define ELF_MAGIC3      'F'
#define ELF_CLASS64     2U
#define ELF_DATA_LSB    1U
#define ELF_VERSION     1U
#define ELF_TYPE_EXEC   2U
#define ELF_MACHINE_X64 62U
#define PT_LOAD         1U

#define PF_X 0x1U
#define PF_W 0x2U

/* Reserve Top 64 KiB Of User Canonical Window For Guarded Stack Region. */
#define ELF_USER_IMAGE_CEILING 0x00007FFFFFFF0000ULL

typedef struct __attribute__((packed)) Elf64Header {
    uint8_t e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint64_t e_entry;
    uint64_t e_phoff;
    uint64_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Elf64Header;

typedef struct __attribute__((packed)) Elf64ProgramHeader {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} Elf64ProgramHeader;

_Static_assert(sizeof(Elf64Header) == 64U, "Elf64Header Must Be 64 Bytes");
_Static_assert(sizeof(Elf64ProgramHeader) == 56U, "Elf64ProgramHeader Must Be 56 Bytes");

static uint64_t align_down_u64(uint64_t value, uint64_t alignment) {
    return value & ~(alignment - 1ULL);
}

static uint64_t align_up_u64(uint64_t value, uint64_t alignment) {
    uint64_t mask = alignment - 1ULL;
    if (value > UINT64_MAX - mask) {
        return UINT64_MAX & ~mask;
    }
    return (value + mask) & ~mask;
}

static bool validate_elf64_header(const Elf64Header *hdr, size_t elf_size) {
    if (elf_size < sizeof(Elf64Header)) {
        return false;
    }
    if (hdr->e_ident[0] != ELF_MAGIC0 ||
        hdr->e_ident[1] != ELF_MAGIC1 ||
        hdr->e_ident[2] != ELF_MAGIC2 ||
        hdr->e_ident[3] != ELF_MAGIC3) {
        return false;
    }
    if (hdr->e_ident[4] != ELF_CLASS64 ||
        hdr->e_ident[5] != ELF_DATA_LSB ||
        hdr->e_ident[6] != ELF_VERSION) {
        return false;
    }
    if (hdr->e_type != ELF_TYPE_EXEC || hdr->e_machine != ELF_MACHINE_X64) {
        return false;
    }
    if (hdr->e_entry < USER_SPACE_MIN_ADDR || hdr->e_entry >= USER_SPACE_MAX_ADDR) {
        return false;
    }
    if (hdr->e_phentsize != sizeof(Elf64ProgramHeader) || hdr->e_phnum == 0U) {
        return false;
    }
    if (hdr->e_phoff > (uint64_t)elf_size) {
        return false;
    }

    uint64_t ph_table_bytes = (uint64_t)hdr->e_phnum * (uint64_t)hdr->e_phentsize;
    if (ph_table_bytes > ((uint64_t)elf_size - hdr->e_phoff)) {
        return false;
    }
    return true;
}

void elf64_release_loaded_frames(ElfLoadResult *result) {
    if (result == NULL) {
        return;
    }
    if (result->mapped_frames != NULL) {
        for (size_t i = 0U; i < result->mapped_frame_count; i++) {
            if (result->mapped_frames[i] != 0ULL) {
                (void)pmm_free_frame(result->mapped_frames[i]);
            }
        }
        kfree(result->mapped_frames);
        result->mapped_frames = NULL;
    }
    result->mapped_frame_count = 0U;
    result->entry_point = 0ULL;
}

bool elf64_load_user_image(AddressSpace *target_space,
                           const void *elf_data,
                           size_t elf_size,
                           ElfLoadResult *out_result) {
    if (target_space == NULL || elf_data == NULL || out_result == NULL) {
        return false;
    }

    memzero(out_result, sizeof(*out_result));

    const Elf64Header *hdr = (const Elf64Header *)elf_data;
    if (!validate_elf64_header(hdr, elf_size)) {
        return false;
    }

    out_result->mapped_frames = (uint64_t *)kcalloc(ELF_MAX_MAPPED_FRAMES, sizeof(uint64_t));
    if (out_result->mapped_frames == NULL) {
        return false;
    }

    const uint8_t *raw_bytes = (const uint8_t *)elf_data;
    const Elf64ProgramHeader *phdrs = (const Elf64ProgramHeader *)(const void *)(raw_bytes + hdr->e_phoff);
    uint64_t hhdm_offset = vmm_get_hhdm_offset();
    bool entry_in_executable_segment = false;

    for (uint16_t i = 0U; i < hdr->e_phnum; i++) {
        const Elf64ProgramHeader *ph = &phdrs[i];
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0ULL) {
            continue;
        }
        /* Enforce Strict W^X: Reject Segments Marked Simultaneously Writable And Executable. */
        if ((ph->p_flags & (PF_W | PF_X)) == (PF_W | PF_X)) {
            elf64_release_loaded_frames(out_result);
            return false;
        }
        if (ph->p_filesz > ph->p_memsz ||
            ph->p_offset > (uint64_t)elf_size ||
            ph->p_filesz > ((uint64_t)elf_size - ph->p_offset)) {
            elf64_release_loaded_frames(out_result);
            return false;
        }
        if (ph->p_vaddr < USER_SPACE_MIN_ADDR ||
            ph->p_vaddr >= ELF_USER_IMAGE_CEILING ||
            ph->p_memsz > (ELF_USER_IMAGE_CEILING - ph->p_vaddr)) {
            elf64_release_loaded_frames(out_result);
            return false;
        }

        uint32_t vmm_flags = VMM_FLAG_USER;
        if ((ph->p_flags & PF_W) != 0U) {
            vmm_flags |= VMM_FLAG_WRITABLE;
        }
        if ((ph->p_flags & PF_X) == 0U) {
            vmm_flags |= VMM_FLAG_NO_EXECUTE;
        }

        uint64_t seg_start = ph->p_vaddr;
        uint64_t seg_file_end = seg_start + ph->p_filesz;
        uint64_t seg_mem_end = seg_start + ph->p_memsz;
        if ((ph->p_flags & PF_X) != 0U &&
            hdr->e_entry >= seg_start &&
            hdr->e_entry < seg_mem_end) {
            entry_in_executable_segment = true;
        }

        uint64_t page_start = align_down_u64(seg_start, PAGE_SIZE);
        uint64_t page_end = align_up_u64(seg_mem_end, PAGE_SIZE);
        if (page_end <= page_start || page_end > ELF_USER_IMAGE_CEILING) {
            elf64_release_loaded_frames(out_result);
            return false;
        }

        for (uint64_t page = page_start; page < page_end; page += PAGE_SIZE) {
            uint64_t phys = 0ULL;
            /* Reject Overlapping PT_LOAD Pages To Prevent Segment Permission Hijacking. */
            if (vmm_translate(target_space, page, &phys, NULL)) {
                elf64_release_loaded_frames(out_result);
                return false;
            }
            if (out_result->mapped_frame_count >= ELF_MAX_MAPPED_FRAMES) {
                elf64_release_loaded_frames(out_result);
                return false;
            }
            phys = pmm_allocate_frame();
            if (phys == 0ULL) {
                elf64_release_loaded_frames(out_result);
                return false;
            }

            memzero((void *)(uintptr_t)(hhdm_offset + phys), PAGE_SIZE);
            if (!vmm_map_page(target_space, page, phys, vmm_flags)) {
                (void)pmm_free_frame(phys);
                elf64_release_loaded_frames(out_result);
                return false;
            }
            out_result->mapped_frames[out_result->mapped_frame_count++] = phys;

            uint64_t copy_start = (page > seg_start) ? page : seg_start;
            uint64_t page_limit = page + PAGE_SIZE;
            uint64_t copy_end = (page_limit < seg_file_end) ? page_limit : seg_file_end;
            if (copy_start < copy_end) {
                uint64_t file_offset = ph->p_offset + (copy_start - seg_start);
                size_t copy_len = (size_t)(copy_end - copy_start);
                size_t in_page_offset = (size_t)(copy_start - page);
                memcpy((uint8_t *)(uintptr_t)(hhdm_offset + phys) + in_page_offset,
                       raw_bytes + file_offset,
                       copy_len);
            }
        }
    }

    if (!entry_in_executable_segment) {
        elf64_release_loaded_frames(out_result);
        return false;
    }

    out_result->entry_point = hdr->e_entry;
    return true;
}
