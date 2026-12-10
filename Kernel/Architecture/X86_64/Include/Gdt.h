#ifndef DOS_X86_64_GDT_H
#define DOS_X86_64_GDT_H

#include <stdint.h>

#define GDT_NULL_SELECTOR        0x00U
#define GDT_KERNEL_CODE_SELECTOR 0x08U
#define GDT_KERNEL_DATA_SELECTOR 0x10U
#define GDT_USER_DATA_SELECTOR   0x18U
#define GDT_USER_CODE_SELECTOR   0x20U
#define GDT_TSS_SELECTOR         0x28U

typedef struct __attribute__((packed)) GdtEntry64 {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_middle;
    uint8_t access;
    uint8_t granularity;
    uint8_t base_high;
} GdtEntry64;

typedef struct __attribute__((packed)) TssDescriptor64 {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t base_middle;
    uint8_t access;
    uint8_t granularity;
    uint8_t base_high;
    uint32_t base_upper;
    uint32_t reserved;
} TssDescriptor64;

typedef struct __attribute__((packed)) TaskStateSegment64 {
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iopb_offset;
} TaskStateSegment64;

typedef struct __attribute__((packed)) GdtPointer {
    uint16_t limit;
    uint64_t base;
} GdtPointer;

void gdt_initialize(void);
void gdt_set_kernel_stack(uint64_t rsp0);
uint64_t gdt_get_kernel_stack(void);

#endif
