#ifndef DOS_KERNEL_VIRTUAL_MEMORY_MANAGER_H
#define DOS_KERNEL_VIRTUAL_MEMORY_MANAGER_H

#include "BootInfo.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum VmmFlags {
    VMM_FLAG_NONE       = 0U,
    VMM_FLAG_WRITABLE   = (1U << 0),
    VMM_FLAG_USER       = (1U << 1),
    VMM_FLAG_NO_EXECUTE = (1U << 2),
    VMM_FLAG_NO_CACHE   = (1U << 3)
} VmmFlags;

typedef struct AddressSpace {
    uint64_t pml4_physical;
} AddressSpace;

void vmm_initialize(const BootInformation *boot_info);
const AddressSpace *vmm_get_kernel_address_space(void);
bool vmm_create_address_space(AddressSpace *out_space);
void vmm_destroy_address_space(AddressSpace *space);
bool vmm_switch_address_space(const AddressSpace *space);
bool vmm_is_canonical_address(uint64_t virtual_address);
bool vmm_map_page(AddressSpace *space,
                  uint64_t virtual_address,
                  uint64_t physical_address,
                  uint32_t flags);
bool vmm_unmap_page(AddressSpace *space,
                    uint64_t virtual_address,
                    uint64_t *out_physical_address);
bool vmm_protect_page(AddressSpace *space, uint64_t virtual_address, uint32_t flags);
bool vmm_translate(const AddressSpace *space,
                   uint64_t virtual_address,
                   uint64_t *out_physical_address,
                   uint64_t *out_raw_pte);
bool vmm_is_nx_enabled(void);
uint64_t vmm_get_hhdm_offset(void);

#endif
