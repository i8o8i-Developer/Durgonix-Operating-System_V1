#include "VirtualMemoryTest.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "VirtualMemoryManager.h"

#include <stddef.h>

#define VMM_TEST_VIRTUAL_ADDR 0x0000000040000000ULL
#define VMM_TEST_MAGIC_VALUE  0x444F5356315F564DULL
#define PTE_PRESENT_BIT       (1ULL << 0)
#define PTE_WRITABLE_BIT      (1ULL << 1)

void vmm_run_self_tests(void) {
    /* Test 1: Canonical Address Validation. */
    if (!vmm_is_canonical_address(0x0000000000000000ULL) ||
        !vmm_is_canonical_address(0x00007FFFFFFFF000ULL) ||
        !vmm_is_canonical_address(0xFFFF800000000000ULL) ||
        !vmm_is_canonical_address(0xFFFFFFFF80000000ULL)) {
        KERNEL_PANIC("VMM Rejected Valid Canonical Virtual Address");
    }

    if (vmm_is_canonical_address(0x0000800000000000ULL) ||
        vmm_is_canonical_address(0xFFFF7FFFFFFFF000ULL)) {
        KERNEL_PANIC("VMM Accepted Non-Canonical Virtual Address");
    }

    /* Test 2: Kernel Virtual Address Translation. */
    const AddressSpace *kernel_space = vmm_get_kernel_address_space();
    uint64_t kernel_phys = 0ULL;
    uint64_t kernel_pte = 0ULL;
    if (!vmm_translate(kernel_space, (uint64_t)(uintptr_t)&vmm_run_self_tests, &kernel_phys, &kernel_pte) ||
        kernel_phys == 0ULL) {
        KERNEL_PANIC("VMM Failed To Translate Active Kernel Code Address");
    }

    /* Test 3: Address Space Creation, Mapping, Protection, Unmapping, And CR3 Switching. */
    PhysicalMemoryStatistics initial_stats;
    pmm_get_statistics(&initial_stats);

    AddressSpace test_space;
    if (!vmm_create_address_space(&test_space)) {
        KERNEL_PANIC("VMM Failed To Create Test Address Space");
    }

    uint64_t test_phys = pmm_allocate_frame();
    if (test_phys == 0ULL) {
        KERNEL_PANIC("PMM Failed To Allocate Test Frame For VMM");
    }

    /* Reject Invalid Map Arguments Before Valid Map. */
    if (vmm_map_page(&test_space, 0x0000800000000000ULL, test_phys, VMM_FLAG_WRITABLE) ||
        vmm_map_page(&test_space, VMM_TEST_VIRTUAL_ADDR + 123ULL, test_phys, VMM_FLAG_WRITABLE) ||
        vmm_map_page(&test_space, VMM_TEST_VIRTUAL_ADDR, 0ULL, VMM_FLAG_WRITABLE)) {
        KERNEL_PANIC("VMM Accepted Invalid Map Parameters");
    }

    if (!vmm_map_page(&test_space,
                      VMM_TEST_VIRTUAL_ADDR,
                      test_phys,
                      VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE)) {
        KERNEL_PANIC("VMM Failed To Map Test Page");
    }

    /* Reject Duplicate Mapping On Already-Mapped Virtual Page. */
    if (vmm_map_page(&test_space, VMM_TEST_VIRTUAL_ADDR, test_phys, VMM_FLAG_WRITABLE)) {
        KERNEL_PANIC("VMM Allowed Duplicate Mapping Without Unmap");
    }

    if (!vmm_switch_address_space(&test_space)) {
        KERNEL_PANIC("VMM Failed To Switch CR3 To Test Address Space");
    }

    /* Kernel Code, Stack, And Serial Must Continue Working Across CR3 Switch. */
    uint64_t resolved_phys = 0ULL;
    uint64_t resolved_pte = 0ULL;
    if (!vmm_translate(&test_space, VMM_TEST_VIRTUAL_ADDR, &resolved_phys, &resolved_pte) ||
        resolved_phys != test_phys ||
        (resolved_pte & (PTE_PRESENT_BIT | PTE_WRITABLE_BIT)) != (PTE_PRESENT_BIT | PTE_WRITABLE_BIT)) {
        KERNEL_PANIC("VMM Translation Or Flags Mismatch Inside Test Address Space");
    }

    volatile uint64_t *mapped_word = (volatile uint64_t *)(uintptr_t)VMM_TEST_VIRTUAL_ADDR;
    *mapped_word = VMM_TEST_MAGIC_VALUE;
    if (*mapped_word != VMM_TEST_MAGIC_VALUE) {
        KERNEL_PANIC("VMM Mapped Page Readback Failed");
    }

    /* Update Permission To Read-Only And Verify PTE Reflects Cleared Writable Bit. */
    if (!vmm_protect_page(&test_space, VMM_TEST_VIRTUAL_ADDR, VMM_FLAG_NO_EXECUTE)) {
        KERNEL_PANIC("VMM Failed To Update Page Protection");
    }
    if (!vmm_translate(&test_space, VMM_TEST_VIRTUAL_ADDR, &resolved_phys, &resolved_pte) ||
        (resolved_pte & PTE_PRESENT_BIT) == 0ULL ||
        (resolved_pte & PTE_WRITABLE_BIT) != 0ULL) {
        KERNEL_PANIC("VMM Protection Update Did Not Clear Writable Bit");
    }
    if (*mapped_word != VMM_TEST_MAGIC_VALUE) {
        KERNEL_PANIC("VMM Read-Only Protected Page Lost Data");
    }

    /* Unmap Page And Verify Translation Fails Afterwards. */
    uint64_t unmapped_phys = 0ULL;
    if (!vmm_unmap_page(&test_space, VMM_TEST_VIRTUAL_ADDR, &unmapped_phys) ||
        unmapped_phys != test_phys) {
        KERNEL_PANIC("VMM Failed To Unmap Test Page");
    }
    if (vmm_unmap_page(&test_space, VMM_TEST_VIRTUAL_ADDR, NULL)) {
        KERNEL_PANIC("VMM Allowed Double Unmap");
    }
    if (vmm_translate(&test_space, VMM_TEST_VIRTUAL_ADDR, &resolved_phys, &resolved_pte)) {
        KERNEL_PANIC("VMM Still Translated Unmapped Virtual Page");
    }

    /* Switch Back To Kernel Address Space And Confirm Clean Tear-Down. */
    if (!vmm_switch_address_space(kernel_space)) {
        KERNEL_PANIC("VMM Failed To Restore Kernel Address Space");
    }
    if (vmm_translate(kernel_space, VMM_TEST_VIRTUAL_ADDR, &resolved_phys, &resolved_pte)) {
        KERNEL_PANIC("Kernel Address Space Polluted By Test Space Lower-Half Mapping");
    }

    vmm_destroy_address_space(&test_space);
    if (!pmm_free_frame(test_phys)) {
        KERNEL_PANIC("PMM Failed To Free VMM Test Frame");
    }

    PhysicalMemoryStatistics final_stats;
    pmm_get_statistics(&final_stats);
    if (final_stats.free_frames != initial_stats.free_frames ||
        final_stats.allocated_frames != initial_stats.allocated_frames) {
        KERNEL_PANIC("VMM Address Space Destruction Leaked Physical Frames");
    }

    serial_write_line("[DOS VMM TEST] PASS: Verified Canonical Checks, Map, Protect, Unmap, And CR3 Switch");
}
