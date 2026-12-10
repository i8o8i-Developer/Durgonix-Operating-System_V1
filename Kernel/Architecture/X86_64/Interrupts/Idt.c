#include "Idt.h"
#include "FreestandingRuntime.h"
#include "Gdt.h"
#include "Pic.h"

#include <stddef.h>
#include <stdint.h>

_Static_assert(sizeof(IdtGateDescriptor64) == 16U, "IdtGateDescriptor64 Must Be 16 Bytes");
_Static_assert(sizeof(InterruptFrame) == 176U, "InterruptFrame Must Be 176 Bytes");

extern void idt_load(const IdtPointer *idtr);
extern const uint64_t isr_stub_table[IDT_EXCEPTION_COUNT];
extern const uint64_t irq_stub_table[IDT_IRQ_COUNT];
extern void isr_stub_spurious(void);

__attribute__((aligned(16)))
static IdtGateDescriptor64 g_idt[IDT_ENTRY_COUNT];
static IdtPointer g_idtr;
static IrqHandlerFn g_irq_handlers[IDT_IRQ_COUNT];

bool idt_set_gate(uint16_t vector, uint64_t handler_address, uint8_t ist_index, uint8_t attributes) {
    if (vector >= IDT_ENTRY_COUNT || handler_address == 0ULL || ist_index > 7U) {
        return false;
    }

    IdtGateDescriptor64 *gate = &g_idt[vector];
    gate->offset_low = (uint16_t)(handler_address & 0xFFFFULL);
    gate->selector = GDT_KERNEL_CODE_SELECTOR;
    gate->ist = (uint8_t)(ist_index & 0x07U);
    gate->attributes = attributes;
    gate->offset_middle = (uint16_t)((handler_address >> 16U) & 0xFFFFULL);
    gate->offset_high = (uint32_t)((handler_address >> 32U) & 0xFFFFFFFFULL);
    gate->reserved = 0U;
    return true;
}

bool idt_register_irq_handler(uint8_t irq_line, IrqHandlerFn handler) {
    if (irq_line >= IDT_IRQ_COUNT) {
        return false;
    }
    g_irq_handlers[irq_line] = handler;
    return true;
}

void idt_initialize(void) {
    memset(g_idt, 0, sizeof(g_idt));
    memset(g_irq_handlers, 0, sizeof(g_irq_handlers));

    for (uint16_t vector = 0U; vector < IDT_EXCEPTION_COUNT; vector++) {
        uint8_t ist = (vector == IDT_DOUBLE_FAULT_VEC) ? 1U : 0U;
        (void)idt_set_gate(vector, isr_stub_table[vector], ist, IDT_ATTR_INTERRUPT_GATE);
    }

    for (uint16_t irq = 0U; irq < IDT_IRQ_COUNT; irq++) {
        (void)idt_set_gate((uint16_t)(IDT_IRQ_BASE_VECTOR + irq),
                           irq_stub_table[irq],
                           0U,
                           IDT_ATTR_INTERRUPT_GATE);
    }

    uint64_t spurious_addr = (uint64_t)(uintptr_t)isr_stub_spurious;
    for (uint16_t vector = (uint16_t)(IDT_IRQ_BASE_VECTOR + IDT_IRQ_COUNT);
         vector < IDT_ENTRY_COUNT;
         vector++) {
        (void)idt_set_gate(vector, spurious_addr, 0U, IDT_ATTR_INTERRUPT_GATE);
    }

    g_idtr.limit = (uint16_t)(sizeof(g_idt) - 1U);
    g_idtr.base = (uint64_t)&g_idt;
    idt_load(&g_idtr);
}

void interrupt_dispatch(const InterruptFrame *frame) {
    if (frame == NULL || frame->vector < IDT_EXCEPTION_COUNT) {
        exception_dispatch(frame);
    }

    if (frame->vector >= IDT_IRQ_BASE_VECTOR &&
        frame->vector < (IDT_IRQ_BASE_VECTOR + IDT_IRQ_COUNT)) {
        uint8_t irq = (uint8_t)(frame->vector - IDT_IRQ_BASE_VECTOR);
        if (pic_is_spurious_irq(irq)) {
            return;
        }

        IrqHandlerFn handler = g_irq_handlers[irq];

        /* Send EOI Before Invoking The Handler So Context Switches Keep IRQs Unblocked. */
        pic_send_eoi(irq);

        if (handler != NULL) {
            handler(frame);
        }
        return;
    }

    exception_dispatch(frame);
}
