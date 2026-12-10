#include "Ps2Mouse.h"
#include "Framebuffer.h"
#include "Idt.h"
#include "InputEvent.h"
#include "Pic.h"
#include "PortIO.h"

#include <stdbool.h>
#include <stddef.h>

#define PS2_DATA_PORT         0x60U
#define PS2_STATUS_PORT       0x64U
#define PS2_CMD_PORT          0x64U
#define PS2_STAT_OUT_FULL     0x01U
#define PS2_STAT_IN_FULL      0x02U
#define PS2_STAT_AUX_DATA     0x20U

#define PS2_CMD_READ_CONFIG   0x20U
#define PS2_CMD_WRITE_CONFIG  0x60U
#define PS2_CMD_ENABLE_AUX    0xA8U
#define PS2_CMD_WRITE_AUX     0xD4U

#define MOUSE_CMD_SET_DEFAULTS 0xF6U
#define MOUSE_CMD_ENABLE_STRM  0xF4U
#define MOUSE_IRQ_LINE         12U
#define MOUSE_WAIT_LIMIT       100000U

static uint8_t g_packet_bytes[3];
static uint8_t g_packet_phase = 0U;
static int32_t g_mouse_x = 320;
static int32_t g_mouse_y = 240;
static uint8_t g_mouse_buttons = 0U;
static int32_t g_max_x = 1279;
static int32_t g_max_y = 799;

static bool wait_input_ready(void) {
    for (uint32_t spin = 0U; spin < MOUSE_WAIT_LIMIT; spin++) {
        if ((port_in_u8(PS2_STATUS_PORT) & PS2_STAT_IN_FULL) == 0U) {
            return true;
        }
    }
    return false;
}

static bool wait_output_ready(void) {
    for (uint32_t spin = 0U; spin < MOUSE_WAIT_LIMIT; spin++) {
        if ((port_in_u8(PS2_STATUS_PORT) & PS2_STAT_OUT_FULL) != 0U) {
            return true;
        }
    }
    return false;
}

static void mouse_write_aux(uint8_t cmd) {
    if (!wait_input_ready()) {
        return;
    }
    port_out_u8(PS2_CMD_PORT, PS2_CMD_WRITE_AUX);
    if (!wait_input_ready()) {
        return;
    }
    port_out_u8(PS2_DATA_PORT, cmd);
    if (wait_output_ready()) {
        (void)port_in_u8(PS2_DATA_PORT); /* Consume ACK 0xFA */
    }
}

void ps2_mouse_process_byte(uint8_t byte_val) {
    if (g_packet_phase == 0U && (byte_val & 0x08U) == 0U) {
        return;
    }

    g_packet_bytes[g_packet_phase++] = byte_val;
    if (g_packet_phase < 3U) {
        return;
    }
    g_packet_phase = 0U;

    uint8_t flags = g_packet_bytes[0];
    if ((flags & 0xC0U) != 0U) {
        return; /* Discard X/Y Overflow Packet */
    }

    int32_t dx = (int32_t)g_packet_bytes[1];
    int32_t dy = (int32_t)g_packet_bytes[2];
    if ((flags & 0x10U) != 0U) {
        dx |= (int32_t)0xFFFFFF00U;
    }
    if ((flags & 0x20U) != 0U) {
        dy |= (int32_t)0xFFFFFF00U;
    }
    dy = -dy; /* Screen Y Grows Downward */

    g_mouse_x += dx;
    g_mouse_y += dy;
    if (g_mouse_x < 0) {
        g_mouse_x = 0;
    } else if (g_mouse_x > g_max_x) {
        g_mouse_x = g_max_x;
    }
    if (g_mouse_y < 0) {
        g_mouse_y = 0;
    } else if (g_mouse_y > g_max_y) {
        g_mouse_y = g_max_y;
    }

    uint8_t new_buttons = (uint8_t)(flags & 0x07U);
    if (dx != 0 || dy != 0) {
        DosInputEvent move_ev = {
            .type = DOS_INPUT_MOUSE_MOVE,
            .dx = dx,
            .dy = dy,
            .x = g_mouse_x,
            .y = g_mouse_y,
            .ascii = 0U,
            .scancode = 0U,
            .pressed = 0U,
            .buttons = new_buttons
        };
        input_event_push(&move_ev);
    }

    if (new_buttons != g_mouse_buttons) {
        DosInputEvent btn_ev = {
            .type = DOS_INPUT_MOUSE_BUTTON,
            .dx = 0,
            .dy = 0,
            .x = g_mouse_x,
            .y = g_mouse_y,
            .ascii = 0U,
            .scancode = 0U,
            .pressed = (new_buttons > g_mouse_buttons) ? 1U : 0U,
            .buttons = new_buttons
        };
        input_event_push(&btn_ev);
        g_mouse_buttons = new_buttons;
    }
}

static void mouse_irq_handler(const InterruptFrame *frame) {
    (void)frame;
    uint8_t status = port_in_u8(PS2_STATUS_PORT);
    if ((status & PS2_STAT_OUT_FULL) != 0U && (status & PS2_STAT_AUX_DATA) != 0U) {
        uint8_t data = port_in_u8(PS2_DATA_PORT);
        ps2_mouse_process_byte(data);
    }
}

DriverStatus ps2_mouse_driver_init(void) {
    FramebufferInfo fb_info;
    framebuffer_get_info(&fb_info);
    if (fb_info.available && fb_info.width > 1ULL && fb_info.height > 1ULL) {
        g_max_x = (int32_t)(fb_info.width - 1ULL);
        g_max_y = (int32_t)(fb_info.height - 1ULL);
        g_mouse_x = (int32_t)(fb_info.width / 2ULL);
        g_mouse_y = (int32_t)(fb_info.height / 2ULL);
    }

    uint8_t status = port_in_u8(PS2_STATUS_PORT);
    if (status == 0xFFU) {
        driver_registry_record("PS/2 Mouse", "Input", DRIVER_STATUS_NOT_PRESENT, "i8042 Floating Bus 0xFF");
        return DRIVER_STATUS_NOT_PRESENT;
    }

    g_packet_phase = 0U;
    g_mouse_buttons = 0U;

    if (!wait_input_ready()) {
        driver_registry_record("PS/2 Mouse", "Input", DRIVER_STATUS_TIMEOUT, "i8042 Auxiliary Enable Timeout");
        return DRIVER_STATUS_TIMEOUT;
    }
    port_out_u8(PS2_CMD_PORT, PS2_CMD_ENABLE_AUX);

    if (wait_input_ready()) {
        port_out_u8(PS2_CMD_PORT, PS2_CMD_READ_CONFIG);
        if (wait_output_ready()) {
            uint8_t cfg = port_in_u8(PS2_DATA_PORT);
            cfg = (uint8_t)((cfg | 0x02U) & ~0x20U); /* Enable IRQ12 & Aux Clock */
            if (wait_input_ready()) {
                port_out_u8(PS2_CMD_PORT, PS2_CMD_WRITE_CONFIG);
                if (wait_input_ready()) {
                    port_out_u8(PS2_DATA_PORT, cfg);
                }
            }
        }
    }

    mouse_write_aux(MOUSE_CMD_SET_DEFAULTS);
    mouse_write_aux(MOUSE_CMD_ENABLE_STRM);

    if (!idt_register_irq_handler(MOUSE_IRQ_LINE, mouse_irq_handler)) {
        driver_registry_record("PS/2 Mouse", "Input", DRIVER_STATUS_INIT_FAILED, "IRQ12 Registration Failed");
        return DRIVER_STATUS_INIT_FAILED;
    }

    pic_unmask_irq(2U); /* Cascade Line Required For Slave PIC IRQs 8..15 */
    pic_unmask_irq(MOUSE_IRQ_LINE);

    driver_registry_record("PS/2 Mouse", "Input", DRIVER_STATUS_OK, "i8042 Aux Stream IRQ12");
    return DRIVER_STATUS_OK;
}

void ps2_mouse_get_position(int32_t *out_x, int32_t *out_y, uint8_t *out_buttons) {
    if (out_x != NULL) {
        *out_x = g_mouse_x;
    }
    if (out_y != NULL) {
        *out_y = g_mouse_y;
    }
    if (out_buttons != NULL) {
        *out_buttons = g_mouse_buttons;
    }
}
