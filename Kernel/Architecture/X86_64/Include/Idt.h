#ifndef DOS_X86_64_IDT_H
#define DOS_X86_64_IDT_H

#include "ArchTypes.h"

#include <stdbool.h>
#include <stdint.h>

#define IDT_ENTRY_COUNT        256U
#define IDT_EXCEPTION_COUNT    32U
#define IDT_IRQ_BASE_VECTOR    32U
#define IDT_IRQ_COUNT          16U
#define IDT_DOUBLE_FAULT_VEC   8U
#define IDT_PAGE_FAULT_VEC     14U

#define IDT_ATTR_INTERRUPT_GATE 0x8EU
#define IDT_ATTR_TRAP_GATE      0x8FU

typedef struct __attribute__((packed)) IdtGateDescriptor64 {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} IdtGateDescriptor64;

typedef struct __attribute__((packed)) IdtPointer {
    uint16_t limit;
    uint64_t base;
} IdtPointer;

typedef void (*IrqHandlerFn)(const InterruptFrame *frame);

void idt_initialize(void);
bool idt_set_gate(uint16_t vector, uint64_t handler_address, uint8_t ist_index, uint8_t attributes);
bool idt_register_irq_handler(uint8_t irq_line, IrqHandlerFn handler);
void interrupt_dispatch(const InterruptFrame *frame);
void exception_dispatch(const InterruptFrame *frame);

#endif
