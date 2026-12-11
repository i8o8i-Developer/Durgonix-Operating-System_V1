#include "UefiSpec.h"
#include "BootInfo.h"

#include <stddef.h>
#include <stdint.h>

#define DOS_HHDM_OFFSET       0xFFFF800000000000ULL
#define KERNEL_VIRTUAL_BASE   0xFFFFFFFF80000000ULL
#define PAGE_SIZE_4K          4096ULL
#define PAGE_SIZE_2M          (2ULL * 1024ULL * 1024ULL)
#define KERNEL_STACK_PAGES    4ULL
#define PT_POOL_PAGES         64ULL
#define MAX_HHDM_GIB          16ULL

#define PTE_PRESENT           (1ULL << 0U)
#define PTE_WRITABLE          (1ULL << 1U)
#define PTE_HUGE_2M           (1ULL << 7U)
#define PTE_NO_EXECUTE        (1ULL << 63U)
#define PF_X                  0x1U
#define PF_W                  0x2U
#define IA32_EFER_MSR         0xC0000080U
#define IA32_EFER_NXE_BIT     (1ULL << 11U)

#define ELF_MAGIC0            0x7FU
#define ELF_MAGIC1            'E'
#define ELF_MAGIC2            'L'
#define ELF_MAGIC3            'F'
#define ELF_CLASS64           2U
#define ELF_DATA_LSB          1U
#define ELF_TYPE_EXEC         2U
#define ELF_MACHINE_X64       62U
#define PT_LOAD               1U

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

__attribute__((noreturn))
extern void EFIAPI dos_uefi_jump_to_kernel(uint64_t pml4_phys,
                                           uint64_t boot_info_virt,
                                           uint64_t kernel_stack_top,
                                           uint64_t kernel_entry_rip);

static uint64_t align_down_u64(uint64_t val, uint64_t align) {
    return val & ~(align - 1ULL);
}

static uint64_t align_up_u64(uint64_t val, uint64_t align) {
    uint64_t mask = align - 1ULL;
    if (val > UINT64_MAX - mask) {
        return UINT64_MAX & ~mask;
    }
    return (val + mask) & ~mask;
}

static bool boot_guid_equals(const EFI_GUID *a, const EFI_GUID *b) {
    if (a->Data1 != b->Data1 || a->Data2 != b->Data2 || a->Data3 != b->Data3) {
        return false;
    }
    for (size_t i = 0U; i < 8U; i++) {
        if (a->Data4[i] != b->Data4[i]) {
            return false;
        }
    }
    return true;
}

static bool boot_cpu_enable_nx(void) {
    uint32_t eax = 0U, ebx = 0U, ecx = 0U, edx = 0U;
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000000U));
    if (eax < 0x80000001U) {
        return false;
    }
    __asm__ volatile("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(0x80000001U));
    if ((edx & (1U << 20U)) == 0U) {
        return false;
    }

    uint32_t lo = 0U, hi = 0U;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(IA32_EFER_MSR));
    uint64_t efer = ((uint64_t)hi << 32U) | (uint64_t)lo;
    if ((efer & IA32_EFER_NXE_BIT) == 0ULL) {
        efer |= IA32_EFER_NXE_BIT;
        __asm__ volatile("wrmsr"
                         :
                         : "c"(IA32_EFER_MSR),
                           "a"((uint32_t)(efer & 0xFFFFFFFFULL)),
                           "d"((uint32_t)(efer >> 32U)));
    }
    return true;
}

static void boot_memset(void *dst, uint8_t value, size_t count) {
    uint8_t *bytes = (uint8_t *)dst;
    for (size_t i = 0U; i < count; i++) {
        bytes[i] = value;
    }
}

static void boot_memcpy(void *dst, const void *src, size_t count) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0U; i < count; i++) {
        d[i] = s[i];
    }
}

static void boot_strcpy(char *dst, const char *src, size_t cap) {
    size_t i = 0U;
    while (src[i] != '\0' && (i + 1U) < cap) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/* Provide Freestanding Symbol Definitions In Case GCC Emits Implicit Calls. */
void *memset(void *dst, int val, size_t count) {
    boot_memset(dst, (uint8_t)val, count);
    return dst;
}

void *memcpy(void *dst, const void *src, size_t count) {
    boot_memcpy(dst, src, count);
    return dst;
}

static void out8(uint16_t port, uint8_t value) {
    __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static uint8_t in8(uint16_t port) {
    uint8_t val = 0U;
    __asm__ volatile("inb %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static void boot_serial_init(void) {
    out8(0x3F8U + 1U, 0x00U);
    out8(0x3F8U + 3U, 0x80U);
    out8(0x3F8U + 0U, 0x01U);
    out8(0x3F8U + 1U, 0x00U);
    out8(0x3F8U + 3U, 0x03U);
    out8(0x3F8U + 2U, 0xC7U);
    out8(0x3F8U + 4U, 0x0BU);
}

static void boot_serial_putc(char ch) {
    if (ch == '\n') {
        for (uint32_t i = 0U; i < 100000U; i++) {
            if ((in8(0x3F8U + 5U) & 0x20U) != 0U) {
                break;
            }
        }
        out8(0x3F8U, (uint8_t)'\r');
    }
    for (uint32_t i = 0U; i < 100000U; i++) {
        if ((in8(0x3F8U + 5U) & 0x20U) != 0U) {
            break;
        }
    }
    out8(0x3F8U, (uint8_t)ch);
}

static void boot_log_line(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *con, const char *ascii) {
    for (size_t i = 0U; ascii[i] != '\0'; i++) {
        boot_serial_putc(ascii[i]);
    }
    boot_serial_putc('\n');

    if (con != NULL && con->OutputString != NULL) {
        CHAR16 wbuf[128];
        size_t pos = 0U;
        for (size_t i = 0U; ascii[i] != '\0' && (pos + 3U) < 128U; i++) {
            wbuf[pos++] = (CHAR16)(uint8_t)ascii[i];
        }
        wbuf[pos++] = (CHAR16)'\r';
        wbuf[pos++] = (CHAR16)'\n';
        wbuf[pos] = 0U;
        (void)con->OutputString(con, wbuf);
    }
}

static MemoryRegionType translate_uefi_mem_type(uint32_t efi_type) {
    switch (efi_type) {
        case EfiConventionalMemory:
            return MEMORY_REGION_USABLE;
        case EfiLoaderCode:
            return MEMORY_REGION_KERNEL_AND_MODULES;
        case EfiLoaderData:
        case EfiBootServicesCode:
        case EfiBootServicesData:
            return MEMORY_REGION_BOOTLOADER_RECLAIMABLE;
        case EfiACPIReclaimMemory:
            return MEMORY_REGION_ACPI_RECLAIMABLE;
        case EfiACPIMemoryNVS:
            return MEMORY_REGION_ACPI_NVS;
        case EfiUnusableMemory:
            return MEMORY_REGION_BAD;
        case EfiReservedMemoryType:
        case EfiRuntimeServicesCode:
        case EfiRuntimeServicesData:
        case EfiMemoryMappedIO:
        case EfiMemoryMappedIOPortSpace:
        case EfiPalCode:
            return MEMORY_REGION_RESERVED;
        default:
            return MEMORY_REGION_UNKNOWN;
    }
}

static uint8_t mask_to_shift(uint32_t mask, uint8_t fallback) {
    if (mask == 0U) {
        return fallback;
    }
    uint8_t shift = 0U;
    while ((mask & 1U) == 0U && shift < 32U) {
        mask >>= 1U;
        shift++;
    }
    return shift;
}

static uint64_t alloc_pt_page(uint64_t *pool_next_phys, uint64_t pool_end_phys) {
    if ((*pool_next_phys + PAGE_SIZE_4K) > pool_end_phys) {
        return 0ULL;
    }
    uint64_t page = *pool_next_phys;
    *pool_next_phys += PAGE_SIZE_4K;
    boot_memset((void *)(uintptr_t)page, 0U, PAGE_SIZE_4K);
    return page;
}

static int map_4k_page(uint64_t *pml4,
                       uint64_t virt,
                       uint64_t phys,
                       uint64_t flags,
                       uint64_t *pool_next_phys,
                       uint64_t pool_end_phys) {
    uint64_t pml4_idx = (virt >> 39U) & 0x1FFULL;
    uint64_t pdpt_idx = (virt >> 30U) & 0x1FFULL;
    uint64_t pd_idx = (virt >> 21U) & 0x1FFULL;
    uint64_t pt_idx = (virt >> 12U) & 0x1FFULL;

    uint64_t *pdpt = NULL;
    if ((pml4[pml4_idx] & PTE_PRESENT) == 0ULL) {
        uint64_t page = alloc_pt_page(pool_next_phys, pool_end_phys);
        if (page == 0ULL) {
            return 0;
        }
        pml4[pml4_idx] = page | PTE_PRESENT | PTE_WRITABLE;
    }
    pdpt = (uint64_t *)(uintptr_t)(pml4[pml4_idx] & 0x000FFFFFFFFFF000ULL);

    uint64_t *pd = NULL;
    if ((pdpt[pdpt_idx] & PTE_PRESENT) == 0ULL) {
        uint64_t page = alloc_pt_page(pool_next_phys, pool_end_phys);
        if (page == 0ULL) {
            return 0;
        }
        pdpt[pdpt_idx] = page | PTE_PRESENT | PTE_WRITABLE;
    }
    pd = (uint64_t *)(uintptr_t)(pdpt[pdpt_idx] & 0x000FFFFFFFFFF000ULL);

    uint64_t *pt = NULL;
    if ((pd[pd_idx] & PTE_PRESENT) == 0ULL) {
        uint64_t page = alloc_pt_page(pool_next_phys, pool_end_phys);
        if (page == 0ULL) {
            return 0;
        }
        pd[pd_idx] = page | PTE_PRESENT | PTE_WRITABLE;
    }
    pt = (uint64_t *)(uintptr_t)(pd[pd_idx] & 0x000FFFFFFFFFF000ULL);

    pt[pt_idx] = (phys & 0x000FFFFFFFFFF000ULL) | flags;
    return 1;
}

static int map_2m_range(uint64_t *pml4,
                        uint64_t virt_base,
                        uint64_t total_bytes,
                        uint64_t leaf_extra_flags,
                        uint64_t *pool_next_phys,
                        uint64_t pool_end_phys) {
    for (uint64_t phys = 0ULL; phys < total_bytes; phys += PAGE_SIZE_2M) {
        uint64_t virt = virt_base + phys;
        uint64_t pml4_idx = (virt >> 39U) & 0x1FFULL;
        uint64_t pdpt_idx = (virt >> 30U) & 0x1FFULL;
        uint64_t pd_idx = (virt >> 21U) & 0x1FFULL;

        if ((pml4[pml4_idx] & PTE_PRESENT) == 0ULL) {
            uint64_t page = alloc_pt_page(pool_next_phys, pool_end_phys);
            if (page == 0ULL) {
                return 0;
            }
            pml4[pml4_idx] = page | PTE_PRESENT | PTE_WRITABLE;
        }
        uint64_t *pdpt = (uint64_t *)(uintptr_t)(pml4[pml4_idx] & 0x000FFFFFFFFFF000ULL);

        if ((pdpt[pdpt_idx] & PTE_PRESENT) == 0ULL) {
            uint64_t page = alloc_pt_page(pool_next_phys, pool_end_phys);
            if (page == 0ULL) {
                return 0;
            }
            pdpt[pdpt_idx] = page | PTE_PRESENT | PTE_WRITABLE;
        }
        uint64_t *pd = (uint64_t *)(uintptr_t)(pdpt[pdpt_idx] & 0x000FFFFFFFFFF000ULL);
        pd[pd_idx] = (phys & 0x000FFFFFFFE00000ULL) | PTE_PRESENT | PTE_WRITABLE | PTE_HUGE_2M | leaf_extra_flags;
    }
    return 1;
}

static int validate_kernel_elf(const uint8_t *buf, uint64_t size, const Elf64Header **out_hdr) {
    if (size < sizeof(Elf64Header)) {
        return 0;
    }
    const Elf64Header *hdr = (const Elf64Header *)(const void *)buf;
    if (hdr->e_ident[0] != ELF_MAGIC0 || hdr->e_ident[1] != ELF_MAGIC1 ||
        hdr->e_ident[2] != ELF_MAGIC2 || hdr->e_ident[3] != ELF_MAGIC3) {
        return 0;
    }
    if (hdr->e_ident[4] != ELF_CLASS64 || hdr->e_ident[5] != ELF_DATA_LSB ||
        hdr->e_type != ELF_TYPE_EXEC || hdr->e_machine != ELF_MACHINE_X64) {
        return 0;
    }
    if (hdr->e_phentsize != sizeof(Elf64ProgramHeader) || hdr->e_phnum == 0U ||
        hdr->e_phoff > size) {
        return 0;
    }
    uint64_t ph_table_bytes = (uint64_t)hdr->e_phnum * (uint64_t)sizeof(Elf64ProgramHeader);
    if (ph_table_bytes > (size - hdr->e_phoff)) {
        return 0;
    }
    *out_hdr = hdr;
    return 1;
}

static void record_region_coalesced(BootInformation *info,
                                    uint64_t base,
                                    uint64_t len,
                                    MemoryRegionType type) {
    if (len == 0ULL) {
        return;
    }
    if (info->memory_region_count > 0ULL) {
        PhysicalMemoryRegion *prev = &info->memory_regions[info->memory_region_count - 1ULL];
        if (prev->region_type == type && (prev->base_address + prev->length_bytes) == base) {
            prev->length_bytes += len;
            return;
        }
    }
    if (info->memory_region_count < MAX_BOOT_MEMORY_REGIONS) {
        PhysicalMemoryRegion *r = &info->memory_regions[info->memory_region_count++];
        r->base_address = base;
        r->length_bytes = len;
        r->region_type = type;
    } else {
        info->memory_regions_truncated = true;
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image_handle, EFI_SYSTEM_TABLE *systab) {
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *con = (systab != NULL) ? systab->ConOut : NULL;
    EFI_BOOT_SERVICES *bs = (systab != NULL) ? systab->BootServices : NULL;

    boot_serial_init();
    if (systab == NULL || bs == NULL) {
        boot_log_line(con, "[DOS BOOTLOADER] ERROR: Invalid UEFI System Table");
        return EFI_INVALID_PARAMETER;
    }

    (void)bs->SetWatchdogTimer(0ULL, 0ULL, 0ULL, NULL);
    boot_log_line(con, "[DOS BOOTLOADER] DOS Custom UEFI Bootloader V1.0.0 Started (No Limine)");

    const EFI_GUID gLoadedImage = {0x5B1B31A1U, 0x9562U, 0x11D2U, {0x8EU,0x3FU,0x00U,0xA0U,0xC9U,0x69U,0x72U,0x3BU}};
    const EFI_GUID gSimpleFs    = {0x964E5B22U, 0x6459U, 0x11D2U, {0x8EU,0x39U,0x00U,0xA0U,0xC9U,0x69U,0x72U,0x3BU}};
    const EFI_GUID gFileInfo    = {0x09576E92U, 0x6D3FU, 0x11D2U, {0x8EU,0x39U,0x00U,0xA0U,0xC9U,0x69U,0x72U,0x3BU}};
    const EFI_GUID gGop         = {0x9042A9DEU, 0x23DCU, 0x4A38U, {0x96U,0xFBU,0x7AU,0xDEU,0xD0U,0x80U,0x51U,0x6AU}};

    EFI_LOADED_IMAGE_PROTOCOL *loaded_img = NULL;
    if (bs->HandleProtocol(image_handle, &gLoadedImage, (void **)&loaded_img) != EFI_SUCCESS ||
        loaded_img == NULL) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: LoadedImage Protocol Unavailable");
        return EFI_NOT_FOUND;
    }

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    if (bs->HandleProtocol(loaded_img->DeviceHandle, &gSimpleFs, (void **)&fs) != EFI_SUCCESS ||
        fs == NULL) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Boot Volume Filesystem Unavailable");
        return EFI_NOT_FOUND;
    }

    EFI_FILE_PROTOCOL *root = NULL;
    if (fs->OpenVolume(fs, &root) != EFI_SUCCESS || root == NULL) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Unable To Open ESP Root Volume");
        return EFI_NOT_FOUND;
    }

    EFI_FILE_PROTOCOL *kfile = NULL;
    const CHAR16 primary_path[] = u"\\boot\\Kernel.elf";
    const CHAR16 backup_path[]  = u"\\boot\\Kernel.bak";

    if (root->Open(root, &kfile, primary_path, EFI_FILE_MODE_READ, 0ULL) != EFI_SUCCESS || kfile == NULL) {
        boot_log_line(con, "[DOS BOOTLOADER] WARNING: Missing \\boot\\Kernel.elf; Trying Recovery \\boot\\Kernel.bak");
        if (root->Open(root, &kfile, backup_path, EFI_FILE_MODE_READ, 0ULL) != EFI_SUCCESS || kfile == NULL) {
            boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Missing \\boot\\Kernel.elf And \\boot\\Kernel.bak");
            (void)bs->Stall(1500000ULL);
            return EFI_NOT_FOUND;
        }
    }

    uint8_t info_buf[256];
    uint64_t info_sz = sizeof(info_buf);
    if (kfile->GetInfo(kfile, &gFileInfo, &info_sz, info_buf) != EFI_SUCCESS) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Failed To Query Kernel File Size");
        (void)kfile->Close(kfile);
        return EFI_NOT_FOUND;
    }

    uint64_t elf_size = ((const EFI_FILE_INFO *)(const void *)info_buf)->FileSize;
    uint64_t elf_pages = align_up_u64(elf_size, PAGE_SIZE_4K) / PAGE_SIZE_4K;
    EFI_PHYSICAL_ADDRESS elf_phys = 0ULL;
    if (elf_size == 0ULL || bs->AllocatePages(AllocateAnyPages, EfiLoaderData, elf_pages, &elf_phys) != EFI_SUCCESS) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Failed To Allocate Kernel File Buffer");
        (void)kfile->Close(kfile);
        return EFI_BUFFER_TOO_SMALL;
    }

    uint64_t read_sz = elf_size;
    if (kfile->Read(kfile, &read_sz, (void *)(uintptr_t)elf_phys) != EFI_SUCCESS || read_sz != elf_size) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Incomplete Read Of Kernel ELF Image");
        (void)kfile->Close(kfile);
        return EFI_NOT_FOUND;
    }
    (void)kfile->Close(kfile);

    const Elf64Header *ehdr = NULL;
    if (!validate_kernel_elf((const uint8_t *)(uintptr_t)elf_phys, elf_size, &ehdr)) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Invalid ELF64 Kernel Header");
        return EFI_INVALID_PARAMETER;
    }

    const Elf64ProgramHeader *phdrs =
        (const Elf64ProgramHeader *)(const void *)((const uint8_t *)(uintptr_t)elf_phys + ehdr->e_phoff);
    uint64_t min_vaddr = UINT64_MAX;
    uint64_t max_vaddr = 0ULL;
    bool entry_in_exec = false;
    for (uint16_t i = 0U; i < ehdr->e_phnum; i++) {
        if (phdrs[i].p_type != PT_LOAD || phdrs[i].p_memsz == 0ULL) {
            continue;
        }
        if ((phdrs[i].p_flags & (PF_W | PF_X)) == (PF_W | PF_X)) {
            boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Kernel Segment Violates W^X");
            return EFI_INVALID_PARAMETER;
        }
        if (phdrs[i].p_filesz > phdrs[i].p_memsz ||
            phdrs[i].p_offset > elf_size ||
            phdrs[i].p_filesz > (elf_size - phdrs[i].p_offset)) {
            boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Invalid Kernel ELF Segment File Bounds");
            return EFI_INVALID_PARAMETER;
        }
        if (phdrs[i].p_vaddr < KERNEL_VIRTUAL_BASE ||
            phdrs[i].p_memsz > (UINT64_MAX - phdrs[i].p_vaddr) ||
            (phdrs[i].p_vaddr + phdrs[i].p_memsz) > (UINT64_MAX - PAGE_SIZE_4K)) {
            boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Kernel Segment Virtual Address Overflow");
            return EFI_INVALID_PARAMETER;
        }
        uint64_t seg_end_raw = phdrs[i].p_vaddr + phdrs[i].p_memsz;
        if ((phdrs[i].p_flags & PF_X) != 0U &&
            ehdr->e_entry >= phdrs[i].p_vaddr &&
            ehdr->e_entry < seg_end_raw) {
            entry_in_exec = true;
        }
        uint64_t seg_start = align_down_u64(phdrs[i].p_vaddr, PAGE_SIZE_4K);
        uint64_t seg_end = align_up_u64(seg_end_raw, PAGE_SIZE_4K);
        if (seg_start < min_vaddr) {
            min_vaddr = seg_start;
        }
        if (seg_end > max_vaddr) {
            max_vaddr = seg_end;
        }
    }

    if (min_vaddr < KERNEL_VIRTUAL_BASE || max_vaddr <= min_vaddr || !entry_in_exec) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Kernel Segments Or Entry Point Invalid");
        return EFI_INVALID_PARAMETER;
    }

    uint64_t kernel_span = max_vaddr - min_vaddr;
    uint64_t kernel_pages = kernel_span / PAGE_SIZE_4K;
    EFI_PHYSICAL_ADDRESS kernel_phys = 0ULL;
    if (bs->AllocatePages(AllocateAnyPages, EfiLoaderCode, kernel_pages, &kernel_phys) != EFI_SUCCESS) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Out Of Memory Loading Kernel Image");
        return EFI_BUFFER_TOO_SMALL;
    }
    boot_memset((void *)(uintptr_t)kernel_phys, 0U, (size_t)kernel_span);

    for (uint16_t i = 0U; i < ehdr->e_phnum; i++) {
        if (phdrs[i].p_type != PT_LOAD || phdrs[i].p_memsz == 0ULL) {
            continue;
        }
        if (phdrs[i].p_filesz > 0ULL) {
            uint64_t dst_off = phdrs[i].p_vaddr - min_vaddr;
            boot_memcpy((void *)(uintptr_t)(kernel_phys + dst_off),
                        (const void *)(uintptr_t)(elf_phys + phdrs[i].p_offset),
                        (size_t)phdrs[i].p_filesz);
        }
    }

    boot_log_line(con, "[DOS BOOTLOADER] Loaded Kernel ELF64 Segments Successfully");

    /* Allocate Kernel Stack, BootInformation Handoff, Page-Table Pool, And MemoryMap Buffer. */
    EFI_PHYSICAL_ADDRESS kstack_phys = 0ULL;
    EFI_PHYSICAL_ADDRESS handoff_phys = 0ULL;
    EFI_PHYSICAL_ADDRESS pt_pool_phys = 0ULL;
    EFI_PHYSICAL_ADDRESS mmap_phys = 0ULL;
    uint64_t mmap_alloc_pages = 8ULL;

    if (bs->AllocatePages(AllocateAnyPages, EfiLoaderCode, KERNEL_STACK_PAGES, &kstack_phys) != EFI_SUCCESS ||
        bs->AllocatePages(AllocateAnyPages, EfiLoaderCode,
                          align_up_u64(sizeof(BootInformation), PAGE_SIZE_4K) / PAGE_SIZE_4K,
                          &handoff_phys) != EFI_SUCCESS ||
        bs->AllocatePages(AllocateAnyPages, EfiLoaderCode, PT_POOL_PAGES, &pt_pool_phys) != EFI_SUCCESS ||
        bs->AllocatePages(AllocateAnyPages, EfiLoaderData, mmap_alloc_pages, &mmap_phys) != EFI_SUCCESS) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Failed To Allocate Boot Page Tables");
        return EFI_BUFFER_TOO_SMALL;
    }

    BootInformation *info = (BootInformation *)(uintptr_t)handoff_phys;
    boot_memset(info, 0U, sizeof(BootInformation));
    info->magic = DOS_BOOT_INFO_MAGIC;
    info->version = DOS_BOOT_INFO_VERSION;
    info->struct_size = (uint32_t)sizeof(BootInformation);
    boot_strcpy(info->boot_protocol_name, "DOS Boot Protocol V1", sizeof(info->boot_protocol_name));
    boot_strcpy(info->bootloader_name, "DOS UEFI Bootloader", sizeof(info->bootloader_name));
    boot_strcpy(info->bootloader_version, "1.0.0", sizeof(info->bootloader_version));
    info->firmware_kind = FIRMWARE_UEFI_64;
    info->has_hhdm = true;
    info->hhdm_offset = DOS_HHDM_OFFSET;

    /* Record ACPI 2.0 (Preferred) Or 1.0 RSDP Physical Address From UEFI Config Table. */
    const EFI_GUID gAcpi20 = {0x8868E871U, 0xE4F1U, 0x11D3U, {0xBCU,0x22U,0x00U,0x80U,0xC7U,0x3CU,0x88U,0x81U}};
    const EFI_GUID gAcpi10 = {0xEB9D2D30U, 0x2D88U, 0x11D3U, {0x9AU,0x16U,0x00U,0x90U,0x27U,0x3FU,0xC1U,0x4DU}};
    if (systab->ConfigurationTable != NULL) {
        for (uint64_t ci = 0ULL; ci < systab->NumberOfTableEntries; ci++) {
            const EFI_CONFIGURATION_TABLE *entry = &systab->ConfigurationTable[ci];
            if (boot_guid_equals(&entry->VendorGuid, &gAcpi20)) {
                info->acpi_rsdp_address = (uint64_t)(uintptr_t)entry->VendorTable;
                break;
            }
            if (info->acpi_rsdp_address == 0ULL && boot_guid_equals(&entry->VendorGuid, &gAcpi10)) {
                info->acpi_rsdp_address = (uint64_t)(uintptr_t)entry->VendorTable;
            }
        }
    }

    /* Query GOP Framebuffer If Available. */
    EFI_GRAPHICS_OUTPUT_PROTOCOL *gop = NULL;
    uint64_t fb_phys_base = 0ULL;
    uint64_t fb_size_bytes = 0ULL;
    if (bs->LocateProtocol(&gGop, NULL, (void **)&gop) == EFI_SUCCESS &&
        gop != NULL && gop->Mode != NULL && gop->Mode->Info != NULL &&
        gop->Mode->FrameBufferBase != 0ULL) {
        const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *gi = gop->Mode->Info;
        fb_phys_base = gop->Mode->FrameBufferBase;
        fb_size_bytes = gop->Mode->FrameBufferSize;
        info->has_framebuffer = true;
        info->framebuffer_address = DOS_HHDM_OFFSET + fb_phys_base;
        info->framebuffer_width = gi->HorizontalResolution;
        info->framebuffer_height = gi->VerticalResolution;
        info->framebuffer_pitch = (uint64_t)gi->PixelsPerScanLine * 4ULL;
        info->framebuffer_bpp = 32U;
        if (gi->PixelFormat == PixelRedGreenBlueReserved8BitPerColor) {
            info->framebuffer_red_shift = 0U;
            info->framebuffer_green_shift = 8U;
            info->framebuffer_blue_shift = 16U;
        } else if (gi->PixelFormat == PixelBitMask) {
            info->framebuffer_red_shift = mask_to_shift(gi->PixelInformation.RedMask, 16U);
            info->framebuffer_green_shift = mask_to_shift(gi->PixelInformation.GreenMask, 8U);
            info->framebuffer_blue_shift = mask_to_shift(gi->PixelInformation.BlueMask, 0U);
        } else {
            info->framebuffer_red_shift = 16U;
            info->framebuffer_green_shift = 8U;
            info->framebuffer_blue_shift = 0U;
        }
    }

    /* Probe Current Highest Physical Address Needed For HHDM Coverage (At Least 4 GiB). */
    uint64_t probe_map_sz = mmap_alloc_pages * PAGE_SIZE_4K;
    uint64_t probe_key = 0ULL;
    uint64_t probe_desc_sz = 0ULL;
    uint32_t probe_desc_ver = 0U;
    uint64_t max_phys = 4ULL * 1024ULL * 1024ULL * 1024ULL;
    if (bs->GetMemoryMap(&probe_map_sz,
                         (EFI_MEMORY_DESCRIPTOR *)(uintptr_t)mmap_phys,
                         &probe_key,
                         &probe_desc_sz,
                         &probe_desc_ver) == EFI_SUCCESS && probe_desc_sz > 0ULL) {
        uint64_t n_desc = probe_map_sz / probe_desc_sz;
        for (uint64_t i = 0ULL; i < n_desc; i++) {
            const EFI_MEMORY_DESCRIPTOR *d =
                (const EFI_MEMORY_DESCRIPTOR *)(const void *)(uintptr_t)(mmap_phys + (i * probe_desc_sz));
            uint64_t end = d->PhysicalStart + (d->NumberOfPages * PAGE_SIZE_4K);
            if (end > max_phys && end <= (MAX_HHDM_GIB * 1024ULL * 1024ULL * 1024ULL)) {
                max_phys = end;
            }
        }
    }
    if (fb_phys_base != 0ULL &&
        fb_size_bytes <= (UINT64_MAX - fb_phys_base) &&
        (fb_phys_base + fb_size_bytes) > max_phys) {
        max_phys = align_up_u64(fb_phys_base + fb_size_bytes, PAGE_SIZE_2M);
    }

    bool nx_supported = boot_cpu_enable_nx();
    uint64_t nx_bit = nx_supported ? PTE_NO_EXECUTE : 0ULL;

    /* Construct Fresh 4-Level Page Tables: Identity + HHDM (NX) + Per-Segment W^X Kernel. */
    uint64_t pool_next = (uint64_t)pt_pool_phys;
    uint64_t pool_end = (uint64_t)pt_pool_phys + (PT_POOL_PAGES * PAGE_SIZE_4K);
    uint64_t pml4_phys = alloc_pt_page(&pool_next, pool_end);
    uint64_t *pml4 = (uint64_t *)(uintptr_t)pml4_phys;

    if (pml4_phys == 0ULL ||
        !map_2m_range(pml4, 0ULL, max_phys, 0ULL, &pool_next, pool_end) ||
        !map_2m_range(pml4, DOS_HHDM_OFFSET, max_phys, nx_bit, &pool_next, pool_end)) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Exhausted Page-Table Allocation Pool");
        return EFI_BUFFER_TOO_SMALL;
    }

    for (uint16_t i = 0U; i < ehdr->e_phnum; i++) {
        if (phdrs[i].p_type != PT_LOAD || phdrs[i].p_memsz == 0ULL) {
            continue;
        }
        uint64_t seg_start = align_down_u64(phdrs[i].p_vaddr, PAGE_SIZE_4K);
        uint64_t seg_end = align_up_u64(phdrs[i].p_vaddr + phdrs[i].p_memsz, PAGE_SIZE_4K);
        uint64_t seg_flags = PTE_PRESENT;
        if ((phdrs[i].p_flags & PF_W) != 0U) {
            seg_flags |= PTE_WRITABLE;
        }
        if ((phdrs[i].p_flags & PF_X) == 0U) {
            seg_flags |= nx_bit;
        }

        for (uint64_t vaddr = seg_start; vaddr < seg_end; vaddr += PAGE_SIZE_4K) {
            uint64_t off = vaddr - min_vaddr;
            if (!map_4k_page(pml4,
                             vaddr,
                             (uint64_t)kernel_phys + off,
                             seg_flags,
                             &pool_next,
                             pool_end)) {
                boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: Failed To Map Higher-Half Kernel Pages");
                return EFI_BUFFER_TOO_SMALL;
            }
        }
    }

    boot_log_line(con, "[DOS BOOTLOADER] Built 4-Level Page Tables (HHDM + Higher-Half Kernel)");
    boot_log_line(con, "[DOS BOOTLOADER] Acquiring Final UEFI Memory Map And Exiting Boot Services...");

    /* Finalize UEFI Memory Map And Exit Boot Services Safely. */
    uint64_t map_size = 0ULL;
    uint64_t map_key = 0ULL;
    uint64_t desc_size = 0ULL;
    uint32_t desc_ver = 0U;
    EFI_STATUS exit_status = EFI_INVALID_PARAMETER;

    for (uint32_t attempt = 0U; attempt < 5U; attempt++) {
        map_size = mmap_alloc_pages * PAGE_SIZE_4K;
        if (bs->GetMemoryMap(&map_size,
                             (EFI_MEMORY_DESCRIPTOR *)(uintptr_t)mmap_phys,
                             &map_key,
                             &desc_size,
                             &desc_ver) != EFI_SUCCESS) {
            return EFI_BUFFER_TOO_SMALL;
        }
        exit_status = bs->ExitBootServices(image_handle, map_key);
        if (exit_status == EFI_SUCCESS) {
            break;
        }
    }

    if (exit_status != EFI_SUCCESS) {
        boot_log_line(con, "[DOS BOOTLOADER] RECOVERABLE ERROR: ExitBootServices Failed");
        return exit_status;
    }

    /* Translate Final UEFI Memory Map Into BootInformation. */
    info->has_memory_map = true;
    uint64_t desc_count = (desc_size > 0ULL) ? (map_size / desc_size) : 0ULL;
    info->memory_map_entry_count = desc_count;

    for (uint64_t i = 0ULL; i < desc_count; i++) {
        const EFI_MEMORY_DESCRIPTOR *d =
            (const EFI_MEMORY_DESCRIPTOR *)(const void *)(uintptr_t)(mmap_phys + (i * desc_size));
        uint64_t length_bytes = d->NumberOfPages * PAGE_SIZE_4K;
        MemoryRegionType rtype = translate_uefi_mem_type(d->Type);

        if (length_bytes == 0ULL) {
            continue;
        }
        record_region_coalesced(info, d->PhysicalStart, length_bytes, rtype);

        if (UINT64_MAX - info->total_memory_bytes >= length_bytes) {
            info->total_memory_bytes += length_bytes;
        }
        if (rtype == MEMORY_REGION_USABLE && UINT64_MAX - info->usable_memory_bytes >= length_bytes) {
            info->usable_memory_bytes += length_bytes;
        }
    }

    if (fb_phys_base != 0ULL && fb_size_bytes != 0ULL) {
        record_region_coalesced(info, fb_phys_base, fb_size_bytes, MEMORY_REGION_FRAMEBUFFER);
    }

    boot_log_line(NULL, "[DOS BOOTLOADER] Exited UEFI Boot Services; Transferring Control To Kernel Entry");

    uint64_t kstack_top_hhdm = DOS_HHDM_OFFSET + (uint64_t)kstack_phys + (KERNEL_STACK_PAGES * PAGE_SIZE_4K);
    uint64_t handoff_virt = DOS_HHDM_OFFSET + (uint64_t)handoff_phys;
    dos_uefi_jump_to_kernel(pml4_phys, handoff_virt, kstack_top_hhdm, ehdr->e_entry);
}
