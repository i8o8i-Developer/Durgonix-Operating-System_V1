#include "Pic.h"
#include "PortIO.h"

#define PIC1_COMMAND_PORT 0x20U
#define PIC1_DATA_PORT    0x21U
#define PIC2_COMMAND_PORT 0xA0U
#define PIC2_DATA_PORT    0xA1U

#define PIC_ICW1_INIT     0x10U
#define PIC_ICW1_ICW4     0x01U
#define PIC_ICW4_8086     0x01U
#define PIC_EOI           0x20U
#define PIC_READ_ISR      0x0BU

void pic_initialize(void) {
    /* Start ICW1 Initialization Sequence In Cascade Mode. */
    port_out_u8(PIC1_COMMAND_PORT, PIC_ICW1_INIT | PIC_ICW1_ICW4);
    port_io_wait();
    port_out_u8(PIC2_COMMAND_PORT, PIC_ICW1_INIT | PIC_ICW1_ICW4);
    port_io_wait();

    /* ICW2: Remap Master PIC To Vectors 32..39 And Slave PIC To Vectors 40..47. */
    port_out_u8(PIC1_DATA_PORT, (uint8_t)PIC_IRQ_VECTOR_BASE);
    port_io_wait();
    port_out_u8(PIC2_DATA_PORT, (uint8_t)(PIC_IRQ_VECTOR_BASE + 8U));
    port_io_wait();

    /* ICW3: Inform Master PIC That Slave Is At IRQ2 (0x04) And Slave Cascade Identity (0x02). */
    port_out_u8(PIC1_DATA_PORT, 0x04U);
    port_io_wait();
    port_out_u8(PIC2_DATA_PORT, 0x02U);
    port_io_wait();

    /* ICW4: Configure 8086/88 Mode. */
    port_out_u8(PIC1_DATA_PORT, PIC_ICW4_8086);
    port_io_wait();
    port_out_u8(PIC2_DATA_PORT, PIC_ICW4_8086);
    port_io_wait();

    /* Mask All Hardware IRQs Until Drivers Explicitly Unmask Their Lines. */
    port_out_u8(PIC1_DATA_PORT, 0xFFU);
    port_out_u8(PIC2_DATA_PORT, 0xFFU);
}

void pic_mask_irq(uint8_t irq_line) {
    if (irq_line >= PIC_IRQ_COUNT) {
        return;
    }

    uint16_t port = (irq_line < 8U) ? PIC1_DATA_PORT : PIC2_DATA_PORT;
    uint8_t bit = (uint8_t)(irq_line & 7U);
    uint8_t mask = (uint8_t)(port_in_u8(port) | (uint8_t)(1U << bit));
    port_out_u8(port, mask);
}

void pic_unmask_irq(uint8_t irq_line) {
    if (irq_line >= PIC_IRQ_COUNT) {
        return;
    }

    if (irq_line >= 8U) {
        /* Unmask Cascade Line IRQ2 On Master PIC When Enabling A Slave IRQ. */
        uint8_t master_mask = (uint8_t)(port_in_u8(PIC1_DATA_PORT) & (uint8_t)(~(1U << 2U)));
        port_out_u8(PIC1_DATA_PORT, master_mask);
    }

    uint16_t port = (irq_line < 8U) ? PIC1_DATA_PORT : PIC2_DATA_PORT;
    uint8_t bit = (uint8_t)(irq_line & 7U);
    uint8_t mask = (uint8_t)(port_in_u8(port) & (uint8_t)(~(1U << bit)));
    port_out_u8(port, mask);
}

bool pic_is_spurious_irq(uint8_t irq_line) {
    if (irq_line == 7U) {
        port_out_u8(PIC1_COMMAND_PORT, PIC_READ_ISR);
        return (port_in_u8(PIC1_COMMAND_PORT) & (1U << 7U)) == 0U;
    }
    if (irq_line == 15U) {
        port_out_u8(PIC2_COMMAND_PORT, PIC_READ_ISR);
        if ((port_in_u8(PIC2_COMMAND_PORT) & (1U << 7U)) == 0U) {
            /* Slave Spurious IRQ15 Still Requires Master PIC EOI For Cascade Line IRQ2. */
            port_out_u8(PIC1_COMMAND_PORT, PIC_EOI);
            return true;
        }
    }
    return false;
}

void pic_send_eoi(uint8_t irq_line) {
    if (irq_line >= 8U) {
        port_out_u8(PIC2_COMMAND_PORT, PIC_EOI);
    }
    port_out_u8(PIC1_COMMAND_PORT, PIC_EOI);
}
