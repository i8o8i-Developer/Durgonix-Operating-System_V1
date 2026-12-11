#include "UserModeTest.h"
#include "ElfLoader.h"
#include "FreestandingRuntime.h"
#include "KernelHeap.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "UserProcess.h"

typedef struct __attribute__((packed)) SynthElf64Header {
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
} SynthElf64Header;

typedef struct __attribute__((packed)) SynthElf64Phdr {
    uint32_t p_type;
    uint32_t p_flags;
    uint64_t p_offset;
    uint64_t p_vaddr;
    uint64_t p_paddr;
    uint64_t p_filesz;
    uint64_t p_memsz;
    uint64_t p_align;
} SynthElf64Phdr;

static void init_synth_elf(SynthElf64Header *h, SynthElf64Phdr *p, uint16_t phnum, uint64_t entry) {
    memzero(h, sizeof(*h));
    memzero(p, sizeof(*p) * (size_t)phnum);
    h->e_ident[0] = 0x7FU;
    h->e_ident[1] = 'E';
    h->e_ident[2] = 'L';
    h->e_ident[3] = 'F';
    h->e_ident[4] = 2U;
    h->e_ident[5] = 1U;
    h->e_ident[6] = 1U;
    h->e_type = 2U;
    h->e_machine = 62U;
    h->e_version = 1U;
    h->e_entry = entry;
    h->e_phoff = sizeof(SynthElf64Header);
    h->e_ehsize = sizeof(SynthElf64Header);
    h->e_phentsize = sizeof(SynthElf64Phdr);
    h->e_phnum = phnum;
}

static void verify_malformed_elf_rejections(void) {
    struct {
        SynthElf64Header hdr;
        SynthElf64Phdr ph[2];
        uint8_t payload[64];
    } __attribute__((packed)) img;

    AddressSpace space;
    if (!vmm_create_address_space(&space)) {
        KERNEL_PANIC("Failed To Create Address Space For ELF Negative Tests");
    }

    ElfLoadResult res;

    /* Case A: W^X Violation (PF_W | PF_X). */
    init_synth_elf(&img.hdr, img.ph, 1U, 0x00400000ULL);
    img.ph[0].p_type = 1U;
    img.ph[0].p_flags = 0x1U | 0x2U;
    img.ph[0].p_offset = sizeof(img.hdr) + sizeof(img.ph);
    img.ph[0].p_vaddr = 0x00400000ULL;
    img.ph[0].p_filesz = 16ULL;
    img.ph[0].p_memsz = 16ULL;
    if (elf64_load_user_image(&space, &img, sizeof(img), &res)) {
        KERNEL_PANIC("ElfLoader Accepted W^X PT_LOAD Segment");
    }

    /* Case B: Stack-Guard Region Overlap (0x00007FFFFFFF8000). */
    init_synth_elf(&img.hdr, img.ph, 1U, 0x00007FFFFFFF8000ULL);
    img.ph[0].p_type = 1U;
    img.ph[0].p_flags = 0x1U;
    img.ph[0].p_offset = sizeof(img.hdr) + sizeof(img.ph);
    img.ph[0].p_vaddr = 0x00007FFFFFFF8000ULL;
    img.ph[0].p_filesz = 16ULL;
    img.ph[0].p_memsz = 4096ULL;
    if (elf64_load_user_image(&space, &img, sizeof(img), &res)) {
        KERNEL_PANIC("ElfLoader Allowed PT_LOAD Overlap Into Stack Guard Window");
    }

    /* Case C: Overlapping PT_LOAD Segments. */
    init_synth_elf(&img.hdr, img.ph, 2U, 0x00400000ULL);
    img.ph[0].p_type = 1U;
    img.ph[0].p_flags = 0x1U;
    img.ph[0].p_offset = sizeof(img.hdr) + sizeof(img.ph);
    img.ph[0].p_vaddr = 0x00400000ULL;
    img.ph[0].p_filesz = 16ULL;
    img.ph[0].p_memsz = 4096ULL;
    img.ph[1].p_type = 1U;
    img.ph[1].p_flags = 0x2U;
    img.ph[1].p_offset = sizeof(img.hdr) + sizeof(img.ph);
    img.ph[1].p_vaddr = 0x00400000ULL;
    img.ph[1].p_filesz = 16ULL;
    img.ph[1].p_memsz = 4096ULL;
    if (elf64_load_user_image(&space, &img, sizeof(img), &res)) {
        KERNEL_PANIC("ElfLoader Allowed Overlapping PT_LOAD Segments");
    }

    /* Case D: e_entry Outside Executable PT_LOAD Segment. */
    init_synth_elf(&img.hdr, img.ph, 1U, 0x00500000ULL);
    img.ph[0].p_type = 1U;
    img.ph[0].p_flags = 0x1U;
    img.ph[0].p_offset = sizeof(img.hdr) + sizeof(img.ph);
    img.ph[0].p_vaddr = 0x00400000ULL;
    img.ph[0].p_filesz = 16ULL;
    img.ph[0].p_memsz = 64ULL;
    if (elf64_load_user_image(&space, &img, sizeof(img), &res)) {
        KERNEL_PANIC("ElfLoader Accepted Out-Of-Segment e_entry");
    }

    vmm_destroy_address_space(&space);
}

void user_mode_run_self_tests(void) {
    PhysicalMemoryStatistics pmm_before;
    pmm_get_statistics(&pmm_before);

    verify_malformed_elf_rejections();

    /* Test 1: Run Valid Ring 3 ELF64 Program Loaded From DFS V1. */
    UserProcessResult hello_res = user_process_run_from_vfs("/System/HelloUser.elf", 101ULL);
    if (!hello_res.launched || hello_res.terminated_by_fault || hello_res.exit_code != 42LL) {
        KERNEL_PANIC("Ring 3 HelloUser.elf Failed Or Returned Unexpected Exit Code");
    }

    /* Test 2: Run Faulting Ring 3 ELF64 Program And Verify Kernel Containment. */
    UserProcessResult fault_res = user_process_run_from_vfs("/System/FaultUser.elf", 102ULL);
    if (!fault_res.launched || !fault_res.terminated_by_fault || fault_res.fault_vector != 14ULL) {
        KERNEL_PANIC("Ring 3 FaultUser.elf Was Not Contained As #PF");
    }

    /* Test 3: Verify Missing ELF Path Fails Safely. */
    UserProcessResult missing_res = user_process_run_from_vfs("/System/NoSuchBinary.elf", 103ULL);
    if (missing_res.launched) {
        KERNEL_PANIC("User Process Launcher Accepted Missing ELF Path");
    }

    PhysicalMemoryStatistics pmm_after;
    pmm_get_statistics(&pmm_after);
    if (pmm_after.allocated_frames != pmm_before.allocated_frames || !heap_verify_integrity()) {
        KERNEL_PANIC("User Process Cleanup Leaked Physical Frames Or Corrupted Kernel Heap");
    }

    serial_write_line("[DOS USER TEST] PASS: Verified Ring 3 ELF64 Execution, Syscall ABI, Pointer Validation, And Fault Isolation");
}
