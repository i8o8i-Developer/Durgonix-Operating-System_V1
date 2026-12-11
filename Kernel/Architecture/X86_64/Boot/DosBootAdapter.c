#include "DosBootAdapter.h"
#include "ArchTypes.h"
#include "FreestandingRuntime.h"
#include "Panic.h"
#include "Serial.h"

#include <stddef.h>

static BootInformation g_kernel_boot_info;

void dos_boot_adapter_start(const BootInformation *handoff) {
    (void)serial_initialize();

    if (handoff == NULL) {
        KERNEL_PANIC("Null BootInformation Pointer Passed To DOS Boot Adapter");
    }
    if (handoff->magic != DOS_BOOT_INFO_MAGIC) {
        KERNEL_PANIC("Invalid DOS Boot Protocol Magic Signature");
    }
    if (handoff->version != DOS_BOOT_INFO_VERSION) {
        KERNEL_PANIC("Unsupported DOS Boot Protocol Version");
    }
    if (handoff->struct_size != (uint32_t)sizeof(BootInformation)) {
        KERNEL_PANIC("DOS BootInformation Structure Size Mismatch");
    }
    if (handoff->memory_region_count > MAX_BOOT_MEMORY_REGIONS) {
        KERNEL_PANIC("BootInformation Memory Region Count Exceeds Limit");
    }

    memcpy(&g_kernel_boot_info, handoff, sizeof(BootInformation));

    /* Drop Temporary Lower-Half Identity Map Now That Execution Is In Higher Half. */
    if (g_kernel_boot_info.has_hhdm) {
        uint64_t cr3_phys = cpu_read_cr3() & ~0xFFFULL;
        uint64_t *pml4 = (uint64_t *)(uintptr_t)(g_kernel_boot_info.hhdm_offset + cr3_phys);
        for (size_t i = 0U; i < 256U; i++) {
            pml4[i] = 0ULL;
        }
        cpu_write_cr3(cr3_phys);
    }

    kernel_main(&g_kernel_boot_info);

    KERNEL_PANIC("kernel_main Returned Unexpectedly");
}
