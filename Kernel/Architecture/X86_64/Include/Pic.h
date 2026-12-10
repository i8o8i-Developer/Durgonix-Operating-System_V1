#ifndef DOS_X86_64_PIC_H
#define DOS_X86_64_PIC_H

#include <stdbool.h>
#include <stdint.h>

#define PIC_IRQ_VECTOR_BASE 32U
#define PIC_IRQ_COUNT       16U

void pic_initialize(void);
void pic_mask_irq(uint8_t irq_line);
void pic_unmask_irq(uint8_t irq_line);
bool pic_is_spurious_irq(uint8_t irq_line);
void pic_send_eoi(uint8_t irq_line);

#endif
