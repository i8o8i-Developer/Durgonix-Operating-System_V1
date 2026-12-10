#include "Gdt.h"
#include "FreestandingRuntime.h"

#include <stdint.h>

#define DOUBLE_FAULT_STACK_SIZE 8192U

typedef struct __attribute__((packed)) GdtTable {
    GdtEntry64 entries[5];
    TssDescriptor64 tss;
} GdtTable;

_Static_assert(sizeof(GdtEntry64) == 8U, "GdtEntry64 Must Be 8 Bytes");
_Static_assert(sizeof(TssDescriptor64) == 16U, "TssDescriptor64 Must Be 16 Bytes");
_Static_assert(sizeof(TaskStateSegment64) == 104U, "TaskStateSegment64 Must Be 104 Bytes");
_Static_assert(sizeof(GdtTable) == 56U, "GdtTable Must Be 56 Bytes");

extern void gdt_flush(const GdtPointer *gdtr, uint16_t code_selector, uint16_t data_selector);
extern void tss_flush(uint16_t tss_selector);

static GdtTable g_gdt;
static TaskStateSegment64 g_tss;
static GdtPointer g_gdtr;

/* Dedicated IST1 Stack Prevents A Corrupted Kernel Stack From Triple-Faulting On #DF. */
__attribute__((aligned(16)))
static uint8_t g_double_fault_stack[DOUBLE_FAULT_STACK_SIZE];

static void set_gdt_entry(size_t index, uint8_t access, uint8_t granularity) {
    g_gdt.entries[index].limit_low = 0U;
    g_gdt.entries[index].base_low = 0U;
    g_gdt.entries[index].base_middle = 0U;
    g_gdt.entries[index].access = access;
    g_gdt.entries[index].granularity = granularity;
    g_gdt.entries[index].base_high = 0U;
}

static void set_tss_descriptor(uint64_t tss_base, uint32_t tss_limit) {
    g_gdt.tss.limit_low = (uint16_t)(tss_limit & 0xFFFFU);
    g_gdt.tss.base_low = (uint16_t)(tss_base & 0xFFFFU);
    g_gdt.tss.base_middle = (uint8_t)((tss_base >> 16U) & 0xFFU);
    g_gdt.tss.access = 0x89U;      /* Present | DPL=0 | 64-Bit Available TSS */
    g_gdt.tss.granularity = (uint8_t)((tss_limit >> 16U) & 0x0FU);
    g_gdt.tss.base_high = (uint8_t)((tss_base >> 24U) & 0xFFU);
    g_gdt.tss.base_upper = (uint32_t)((tss_base >> 32U) & 0xFFFFFFFFU);
    g_gdt.tss.reserved = 0U;
}

void gdt_initialize(void) {
    memset(&g_gdt, 0, sizeof(g_gdt));
    memset(&g_tss, 0, sizeof(g_tss));

    /* Configure IST1 Top Address (Stacks Grow Downward On x86_64). */
    g_tss.ist[0] = (uint64_t)&g_double_fault_stack[DOUBLE_FAULT_STACK_SIZE];
    g_tss.iopb_offset = (uint16_t)sizeof(TaskStateSegment64);

    /* 0x00: Null Descriptor */
    set_gdt_entry(0U, 0x00U, 0x00U);
    /* 0x08: Kernel 64-Bit Code (Present | Ring 0 | Code | Readable, Long Mode L=1) */
    set_gdt_entry(1U, 0x9AU, 0x20U);
    /* 0x10: Kernel Data (Present | Ring 0 | Data | Writable) */
    set_gdt_entry(2U, 0x92U, 0x00U);
    /* 0x18: User Data (Present | Ring 3 | Data | Writable) - Placed Before User Code For SYSRET */
    set_gdt_entry(3U, 0xF2U, 0x00U);
    /* 0x20: User 64-Bit Code (Present | Ring 3 | Code | Readable, Long Mode L=1) */
    set_gdt_entry(4U, 0xFAU, 0x20U);
    /* 0x28: 64-Bit Task State Segment */
    set_tss_descriptor((uint64_t)&g_tss, (uint32_t)(sizeof(TaskStateSegment64) - 1U));

    g_gdtr.limit = (uint16_t)(sizeof(GdtTable) - 1U);
    g_gdtr.base = (uint64_t)&g_gdt;

    gdt_flush(&g_gdtr, GDT_KERNEL_CODE_SELECTOR, GDT_KERNEL_DATA_SELECTOR);
    tss_flush(GDT_TSS_SELECTOR);
}

void gdt_set_kernel_stack(uint64_t rsp0) {
    g_tss.rsp[0] = rsp0;
}

uint64_t gdt_get_kernel_stack(void) {
    return g_tss.rsp[0];
}
