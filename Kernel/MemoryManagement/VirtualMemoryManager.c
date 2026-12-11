#include "VirtualMemoryManager.h"
#include "ArchTypes.h"
#include "Cpuid.h"
#include "FreestandingRuntime.h"
#include "Panic.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "Spinlock.h"

#include <stddef.h>

#define PTE_PRESENT       (1ULL << 0)
#define PTE_WRITABLE      (1ULL << 1)
#define PTE_USER          (1ULL << 2)
#define PTE_WRITE_THROUGH (1ULL << 3)
#define PTE_CACHE_DISABLE (1ULL << 4)
#define PTE_HUGE_PAGE     (1ULL << 7)
#define PTE_NO_EXECUTE    (1ULL << 63)
#define PTE_ADDR_MASK     0x000FFFFFFFFFF000ULL

#define PAGE_TABLE_ENTRIES 512U
#define HIGHER_HALF_START_INDEX 256U

static AddressSpace g_kernel_address_space;
static uint64_t g_hhdm_offset = 0ULL;
static bool g_nx_enabled = false;
static bool g_vmm_initialized = false;
static Spinlock g_vmm_lock = SPINLOCK_INIT;

static uint64_t *physical_to_table_ptr(uint64_t table_physical) {
    return (uint64_t *)(uintptr_t)(g_hhdm_offset + table_physical);
}

static uint64_t active_cr3_physical(void) {
    return cpu_read_cr3() & PTE_ADDR_MASK;
}

static void invalidate_if_active(const AddressSpace *space, uint64_t virtual_address) {
    if (space->pml4_physical == active_cr3_physical()) {
        cpu_invlpg(virtual_address);
    }
}

static uint64_t pml4_index(uint64_t vaddr) {
    return (vaddr >> 39U) & 0x1FFULL;
}

static uint64_t pdpt_index(uint64_t vaddr) {
    return (vaddr >> 30U) & 0x1FFULL;
}

static uint64_t pd_index(uint64_t vaddr) {
    return (vaddr >> 21U) & 0x1FFULL;
}

static uint64_t pt_index(uint64_t vaddr) {
    return (vaddr >> 12U) & 0x1FFULL;
}

static uint64_t build_leaf_pte_flags(uint32_t vmm_flags) {
    uint64_t pte_flags = PTE_PRESENT;

    if ((vmm_flags & VMM_FLAG_WRITABLE) != 0U) {
        pte_flags |= PTE_WRITABLE;
    }
    if ((vmm_flags & VMM_FLAG_USER) != 0U) {
        pte_flags |= PTE_USER;
    }
    if ((vmm_flags & VMM_FLAG_NO_CACHE) != 0U) {
        pte_flags |= (PTE_WRITE_THROUGH | PTE_CACHE_DISABLE);
    }
    if (((vmm_flags & VMM_FLAG_NO_EXECUTE) != 0U) && g_nx_enabled) {
        pte_flags |= PTE_NO_EXECUTE;
    }

    return pte_flags;
}

static uint64_t *walk_or_allocate_next_table(uint64_t *parent_table,
                                             uint64_t index,
                                             bool allow_user,
                                             uint64_t *out_allocated_phys) {
    *out_allocated_phys = 0ULL;
    uint64_t entry = parent_table[index];

    if ((entry & PTE_PRESENT) != 0ULL) {
        if ((entry & PTE_HUGE_PAGE) != 0ULL) {
            return NULL;
        }
        if (allow_user && ((entry & PTE_USER) == 0ULL)) {
            parent_table[index] = entry | PTE_USER;
        }
        return physical_to_table_ptr(entry & PTE_ADDR_MASK);
    }

    uint64_t new_table_phys = pmm_allocate_frame();
    if (new_table_phys == 0ULL) {
        return NULL;
    }

    uint64_t *new_table = physical_to_table_ptr(new_table_phys);
    memset(new_table, 0, PAGE_SIZE);

    uint64_t dir_flags = PTE_PRESENT | PTE_WRITABLE;
    if (allow_user) {
        dir_flags |= PTE_USER;
    }

    parent_table[index] = new_table_phys | dir_flags;
    *out_allocated_phys = new_table_phys;
    return new_table;
}

static void free_page_table_level(uint64_t table_phys, uint32_t level, uint32_t max_entries) {
    const uint64_t *table = physical_to_table_ptr(table_phys);

    if (level > 1U) {
        for (uint32_t i = 0U; i < max_entries; i++) {
            uint64_t entry = table[i];
            if ((entry & PTE_PRESENT) != 0ULL && (entry & PTE_HUGE_PAGE) == 0ULL) {
                free_page_table_level(entry & PTE_ADDR_MASK, level - 1U, PAGE_TABLE_ENTRIES);
            }
        }
    }

    (void)pmm_free_frame(table_phys);
}

void vmm_initialize(const BootInformation *boot_info) {
    if (boot_info == NULL) {
        KERNEL_PANIC("Null BootInformation Pointer Passed To vmm_initialize");
    }
    if (!boot_info->has_hhdm) {
        KERNEL_PANIC("HHDM Offset Required For Virtual Memory Manager");
    }
    if ((cpu_read_cr4() & CR4_LA57_BIT) != 0ULL) {
        KERNEL_PANIC("5-Level Paging Is Unsupported By DOS V1 Milestone 4");
    }

    g_hhdm_offset = boot_info->hhdm_offset;

    /* Ensure Supervisor Write-Protect (CR0.WP) Is Enforced For Read-Only Pages. */
    uint64_t cr0 = cpu_read_cr0();
    if ((cr0 & CR0_WP_BIT) == 0ULL) {
        cpu_write_cr0(cr0 | CR0_WP_BIT);
    }

    CpuFeatures features;
    cpuid_detect_features(&features);
    g_nx_enabled = false;
    if (features.has_nx) {
        uint64_t efer = cpu_read_msr(IA32_EFER_MSR);
        if ((efer & IA32_EFER_NXE_BIT) == 0ULL) {
            cpu_write_msr(IA32_EFER_MSR, efer | IA32_EFER_NXE_BIT);
        }
        g_nx_enabled = true;
    }

    g_kernel_address_space.pml4_physical = active_cr3_physical();
    g_vmm_initialized = true;

    serial_write_string("[DOS VMM] 4-Level Paging Active (CR3=");
    serial_write_hex_u64(g_kernel_address_space.pml4_physical);
    serial_write_string(", NX=");
    serial_write_string(g_nx_enabled ? "Enabled" : "Unavailable");
    serial_write_line(")");
}

const AddressSpace *vmm_get_kernel_address_space(void) {
    return &g_kernel_address_space;
}

bool vmm_create_address_space(AddressSpace *out_space) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_vmm_lock);
    if (!g_vmm_initialized || out_space == NULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    uint64_t new_pml4_phys = pmm_allocate_frame();
    if (new_pml4_phys == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    uint64_t *new_pml4 = physical_to_table_ptr(new_pml4_phys);
    const uint64_t *kernel_pml4 = physical_to_table_ptr(g_kernel_address_space.pml4_physical);

    /* Clear Lower-Half User Slots And Share Higher-Half Kernel Slots (256..511). */
    memset(new_pml4, 0, HIGHER_HALF_START_INDEX * sizeof(uint64_t));
    memcpy(&new_pml4[HIGHER_HALF_START_INDEX],
           &kernel_pml4[HIGHER_HALF_START_INDEX],
           (PAGE_TABLE_ENTRIES - HIGHER_HALF_START_INDEX) * sizeof(uint64_t));

    out_space->pml4_physical = new_pml4_phys;
    spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
    return true;
}

void vmm_destroy_address_space(AddressSpace *space) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_vmm_lock);
    if (!g_vmm_initialized || space == NULL || space->pml4_physical == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return;
    }
    if (space->pml4_physical == g_kernel_address_space.pml4_physical ||
        space->pml4_physical == active_cr3_physical()) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        KERNEL_PANIC("Attempted To Destroy Kernel Or Currently Active Address Space");
    }

    /* Reclaim Only Lower-Half Intermediate Page Tables; Higher-Half Slots Are Shared. */
    free_page_table_level(space->pml4_physical, 4U, HIGHER_HALF_START_INDEX);
    space->pml4_physical = 0ULL;
    spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
}

bool vmm_switch_address_space(const AddressSpace *space) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_vmm_lock);
    if (!g_vmm_initialized || space == NULL || space->pml4_physical == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }
    cpu_write_cr3(space->pml4_physical);
    spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
    return true;
}

bool vmm_is_canonical_address(uint64_t virtual_address) {
    uint64_t top_bits = virtual_address >> 47U;
    return (top_bits == 0ULL) || (top_bits == 0x1FFFFULL);
}

bool vmm_map_page(AddressSpace *space,
                  uint64_t virtual_address,
                  uint64_t physical_address,
                  uint32_t flags) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_vmm_lock);
    if (!g_vmm_initialized || space == NULL || space->pml4_physical == 0ULL ||
        !vmm_is_canonical_address(virtual_address) ||
        (virtual_address & (PAGE_SIZE - 1ULL)) != 0ULL ||
        (physical_address & (PAGE_SIZE - 1ULL)) != 0ULL ||
        physical_address == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    bool allow_user = (flags & VMM_FLAG_USER) != 0U;
    uint64_t *pml4 = physical_to_table_ptr(space->pml4_physical);

    uint64_t alloc_pdpt = 0ULL;
    uint64_t alloc_pd = 0ULL;
    uint64_t alloc_pt = 0ULL;

    uint64_t *pdpt = walk_or_allocate_next_table(pml4, pml4_index(virtual_address), allow_user, &alloc_pdpt);
    if (pdpt == NULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    uint64_t *pd = walk_or_allocate_next_table(pdpt, pdpt_index(virtual_address), allow_user, &alloc_pd);
    if (pd == NULL) {
        if (alloc_pdpt != 0ULL) {
            pml4[pml4_index(virtual_address)] = 0ULL;
            (void)pmm_free_frame(alloc_pdpt);
        }
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    uint64_t *pt = walk_or_allocate_next_table(pd, pd_index(virtual_address), allow_user, &alloc_pt);
    if (pt == NULL) {
        if (alloc_pd != 0ULL) {
            pdpt[pdpt_index(virtual_address)] = 0ULL;
            (void)pmm_free_frame(alloc_pd);
        }
        if (alloc_pdpt != 0ULL) {
            pml4[pml4_index(virtual_address)] = 0ULL;
            (void)pmm_free_frame(alloc_pdpt);
        }
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    uint64_t pt_idx = pt_index(virtual_address);
    if ((pt[pt_idx] & PTE_PRESENT) != 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    pt[pt_idx] = (physical_address & PTE_ADDR_MASK) | build_leaf_pte_flags(flags);
    invalidate_if_active(space, virtual_address);
    spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
    return true;
}

static uint64_t *find_leaf_pt_entry(const AddressSpace *space, uint64_t virtual_address) {
    if (!g_vmm_initialized || space == NULL || space->pml4_physical == 0ULL) {
        return NULL;
    }
    if (!vmm_is_canonical_address(virtual_address) ||
        (virtual_address & (PAGE_SIZE - 1ULL)) != 0ULL) {
        return NULL;
    }

    const uint64_t *pml4 = physical_to_table_ptr(space->pml4_physical);
    uint64_t pml4_entry = pml4[pml4_index(virtual_address)];
    if ((pml4_entry & PTE_PRESENT) == 0ULL) {
        return NULL;
    }

    const uint64_t *pdpt = physical_to_table_ptr(pml4_entry & PTE_ADDR_MASK);
    uint64_t pdpt_entry = pdpt[pdpt_index(virtual_address)];
    if ((pdpt_entry & PTE_PRESENT) == 0ULL || (pdpt_entry & PTE_HUGE_PAGE) != 0ULL) {
        return NULL;
    }

    const uint64_t *pd = physical_to_table_ptr(pdpt_entry & PTE_ADDR_MASK);
    uint64_t pd_entry = pd[pd_index(virtual_address)];
    if ((pd_entry & PTE_PRESENT) == 0ULL || (pd_entry & PTE_HUGE_PAGE) != 0ULL) {
        return NULL;
    }

    uint64_t *pt = physical_to_table_ptr(pd_entry & PTE_ADDR_MASK);
    return &pt[pt_index(virtual_address)];
}

bool vmm_unmap_page(AddressSpace *space,
                    uint64_t virtual_address,
                    uint64_t *out_physical_address) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_vmm_lock);
    uint64_t *leaf = find_leaf_pt_entry(space, virtual_address);
    if (leaf == NULL || (*leaf & PTE_PRESENT) == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    if (out_physical_address != NULL) {
        *out_physical_address = (*leaf & PTE_ADDR_MASK);
    }

    *leaf = 0ULL;
    invalidate_if_active(space, virtual_address);
    spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
    return true;
}

bool vmm_protect_page(AddressSpace *space, uint64_t virtual_address, uint32_t flags) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_vmm_lock);
    uint64_t *leaf = find_leaf_pt_entry(space, virtual_address);
    if (leaf == NULL || (*leaf & PTE_PRESENT) == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    uint64_t phys = (*leaf & PTE_ADDR_MASK);
    *leaf = phys | build_leaf_pte_flags(flags);
    invalidate_if_active(space, virtual_address);
    spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
    return true;
}

bool vmm_translate(const AddressSpace *space,
                   uint64_t virtual_address,
                   uint64_t *out_physical_address,
                   uint64_t *out_raw_pte) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_vmm_lock);
    if (!g_vmm_initialized || space == NULL || space->pml4_physical == 0ULL ||
        !vmm_is_canonical_address(virtual_address)) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    const uint64_t *pml4 = physical_to_table_ptr(space->pml4_physical);
    uint64_t pml4_entry = pml4[pml4_index(virtual_address)];
    if ((pml4_entry & PTE_PRESENT) == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    const uint64_t *pdpt = physical_to_table_ptr(pml4_entry & PTE_ADDR_MASK);
    uint64_t pdpt_entry = pdpt[pdpt_index(virtual_address)];
    if ((pdpt_entry & PTE_PRESENT) == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }
    if ((pdpt_entry & PTE_HUGE_PAGE) != 0ULL) {
        if (out_physical_address != NULL) {
            *out_physical_address = (pdpt_entry & 0x000FFFFFC0000000ULL) | (virtual_address & 0x3FFFFFFFULL);
        }
        if (out_raw_pte != NULL) {
            *out_raw_pte = pdpt_entry;
        }
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return true;
    }

    const uint64_t *pd = physical_to_table_ptr(pdpt_entry & PTE_ADDR_MASK);
    uint64_t pd_entry = pd[pd_index(virtual_address)];
    if ((pd_entry & PTE_PRESENT) == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }
    if ((pd_entry & PTE_HUGE_PAGE) != 0ULL) {
        if (out_physical_address != NULL) {
            *out_physical_address = (pd_entry & 0x000FFFFFFFE00000ULL) | (virtual_address & 0x1FFFFFULL);
        }
        if (out_raw_pte != NULL) {
            *out_raw_pte = pd_entry;
        }
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return true;
    }

    const uint64_t *pt = physical_to_table_ptr(pd_entry & PTE_ADDR_MASK);
    uint64_t pt_entry = pt[pt_index(virtual_address)];
    if ((pt_entry & PTE_PRESENT) == 0ULL) {
        spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
        return false;
    }

    if (out_physical_address != NULL) {
        *out_physical_address = (pt_entry & PTE_ADDR_MASK) | (virtual_address & 0xFFFULL);
    }
    if (out_raw_pte != NULL) {
        *out_raw_pte = pt_entry;
    }
    spinlock_release_irqrestore(&g_vmm_lock, saved_rflags);
    return true;
}

bool vmm_is_nx_enabled(void) {
    return g_nx_enabled;
}

uint64_t vmm_get_hhdm_offset(void) {
    return g_hhdm_offset;
}
