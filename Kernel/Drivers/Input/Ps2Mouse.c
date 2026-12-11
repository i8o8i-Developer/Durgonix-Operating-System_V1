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

#define VMMOUSE_MAGIC               0x564D5868U
#define VMMOUSE_PORT                0x5658U
#define VMMOUSE_VERSION_ID          0x3442554AU
#define VMMOUSE_CMD_GETVERSION      10U
#define VMMOUSE_CMD_ABSPOINTER_DATA 39U
#define VMMOUSE_CMD_ABSPOINTER_STAT 40U
#define VMMOUSE_CMD_ABSPOINTER_CMD  41U
#define VMMOUSE_SUBCMD_READ_ID      0x45414552U
#define VMMOUSE_SUBCMD_REQ_ABSOLUTE 0x53424152U
#define VMMOUSE_BTN_LEFT            0x20U
#define VMMOUSE_BTN_RIGHT           0x10U
#define VMMOUSE_BTN_MIDDLE          0x08U

typedef struct VmMouseRegs {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
} VmMouseRegs;

static uint8_t g_packet_bytes[3];
static uint8_t g_packet_phase = 0U;
static int32_t g_mouse_x = 320;
static int32_t g_mouse_y = 240;
static uint8_t g_mouse_buttons = 0U;
static int32_t g_max_x = 1279;
static int32_t g_max_y = 799;
static bool g_vmmouse_active = false;

static void vmmouse_call(uint32_t cmd, uint32_t arg_ebx, VmMouseRegs *out) {
    uint32_t rax = VMMOUSE_MAGIC;
    uint32_t rbx = arg_ebx;
    uint32_t rcx = cmd;
    uint32_t rdx = VMMOUSE_PORT;
    uint32_t rsi = 0U;
    uint32_t rdi = 0U;
    __asm__ volatile(
        "inl %%dx, %%eax"
        : "+a"(rax), "+b"(rbx), "+c"(rcx), "+d"(rdx), "+S"(rsi), "+D"(rdi)
        :
        : "memory"
    );
    if (out != NULL) {
        out->eax = rax;
        out->ebx = rbx;
        out->ecx = rcx;
        out->edx = rdx;
    }
}

static bool vmmouse_try_enable(void) {
    VmMouseRegs regs;
    vmmouse_call(VMMOUSE_CMD_GETVERSION, 0U, &regs);
    if (regs.ebx != VMMOUSE_MAGIC) {
        return false;
    }

    vmmouse_call(VMMOUSE_CMD_ABSPOINTER_CMD, VMMOUSE_SUBCMD_READ_ID, &regs);
    vmmouse_call(VMMOUSE_CMD_ABSPOINTER_STAT, 0U, &regs);
    if ((regs.eax & 0xFFFF0000U) == 0xFFFF0000U || (regs.eax & 0xFFFFU) < 1U) {
        return false;
    }

    vmmouse_call(VMMOUSE_CMD_ABSPOINTER_DATA, 1U, &regs);
    if (regs.eax != VMMOUSE_VERSION_ID) {
        return false;
    }

    vmmouse_call(VMMOUSE_CMD_ABSPOINTER_CMD, VMMOUSE_SUBCMD_REQ_ABSOLUTE, &regs);
    return true;
}

static void vmmouse_poll_packets(void) {
    for (uint32_t loop = 0U; loop < 16U; loop++) {
        VmMouseRegs stat;
        vmmouse_call(VMMOUSE_CMD_ABSPOINTER_STAT, 0U, &stat);
        if ((stat.eax & 0xFFFF0000U) == 0xFFFF0000U) {
            break;
        }
        uint32_t words = stat.eax & 0xFFFFU;
        if (words < 4U) {
            break;
        }

        VmMouseRegs pkt;
        vmmouse_call(VMMOUSE_CMD_ABSPOINTER_DATA, 4U, &pkt);

        int32_t new_x = (int32_t)(((uint64_t)(pkt.ebx & 0xFFFFU) * (uint64_t)(g_max_x + 1)) >> 16U);
        int32_t new_y = (int32_t)(((uint64_t)(pkt.ecx & 0xFFFFU) * (uint64_t)(g_max_y + 1)) >> 16U);
        if (new_x < 0) {
            new_x = 0;
        } else if (new_x > g_max_x) {
            new_x = g_max_x;
        }
        if (new_y < 0) {
            new_y = 0;
        } else if (new_y > g_max_y) {
            new_y = g_max_y;
        }

        int32_t dx = new_x - g_mouse_x;
        int32_t dy = new_y - g_mouse_y;
        g_mouse_x = new_x;
        g_mouse_y = new_y;

        uint8_t new_buttons = 0U;
        if ((pkt.eax & VMMOUSE_BTN_LEFT) != 0U) {
            new_buttons |= 0x01U;
        }
        if ((pkt.eax & VMMOUSE_BTN_RIGHT) != 0U) {
            new_buttons |= 0x02U;
        }
        if ((pkt.eax & VMMOUSE_BTN_MIDDLE) != 0U) {
            new_buttons |= 0x04U;
        }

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
}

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
        if (g_vmmouse_active) {
            vmmouse_poll_packets();
        } else {
            ps2_mouse_process_byte(data);
        }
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
    g_vmmouse_active = vmmouse_try_enable();

    if (!idt_register_irq_handler(MOUSE_IRQ_LINE, mouse_irq_handler)) {
        driver_registry_record("PS/2 Mouse", "Input", DRIVER_STATUS_INIT_FAILED, "IRQ12 Registration Failed");
        return DRIVER_STATUS_INIT_FAILED;
    }

    pic_unmask_irq(2U); /* Cascade Line Required For Slave PIC IRQs 8..15 */
    pic_unmask_irq(MOUSE_IRQ_LINE);

    driver_registry_record("PS/2 Mouse",
                           "Input",
                           DRIVER_STATUS_OK,
                           g_vmmouse_active ? "i8042 + VMMouse Absolute IRQ12" : "i8042 Aux Stream IRQ12");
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
