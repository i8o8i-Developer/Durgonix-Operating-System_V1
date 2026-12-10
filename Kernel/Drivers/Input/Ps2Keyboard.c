#include "Keyboard.h"
#include "FreestandingRuntime.h"
#include "Idt.h"
#include "Pic.h"
#include "PortIO.h"
#include "Spinlock.h"

#include <stddef.h>

#define PS2_DATA_PORT         0x60U
#define PS2_STATUS_PORT       0x64U
#define PS2_STATUS_OUT_FULL   0x01U
#define PS2_IRQ_LINE          1U
#define PS2_FLUSH_LIMIT       256U

#define SCANCODE_EXTENDED     0xE0U
#define SCANCODE_LEFT_SHIFT   0x2AU
#define SCANCODE_RIGHT_SHIFT  0x36U
#define SCANCODE_CTRL         0x1DU
#define SCANCODE_CAPS_LOCK    0x3AU

static KeyEvent g_key_ring[KEYBOARD_BUFFER_CAPACITY];
static uint32_t g_ring_head = 0U;
static uint32_t g_ring_tail = 0U;
static uint64_t g_dropped_events = 0ULL;

static bool g_shift_held = false;
static bool g_ctrl_held = false;
static bool g_caps_lock = false;
static bool g_extended_prefix = false;
static bool g_keyboard_ready = false;
static Spinlock g_keyboard_lock = SPINLOCK_INIT;

static const char SCANCODE_SET1_LOWER[128] = {
    0,   27,  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0,  'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0,   '*', 0,  ' ', 0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   '-', 0,   0,   0,   '+', 0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0
};

static const char SCANCODE_SET1_UPPER[128] = {
    0,   27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b', '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0,  'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0,  '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0,   '*', 0,  ' ', 0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   '-', 0,   0,   0,   '+', 0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0
};

static bool is_ascii_alpha(char ch) {
    return (ch >= 'a' && ch <= 'z');
}

static char decode_ascii(uint8_t base_code) {
    if (base_code >= 128U) {
        return 0;
    }

    char lower = SCANCODE_SET1_LOWER[base_code];
    if (lower == 0) {
        return 0;
    }

    bool use_upper = g_shift_held;
    if (is_ascii_alpha(lower) && g_caps_lock) {
        use_upper = !use_upper;
    }

    return use_upper ? SCANCODE_SET1_UPPER[base_code] : lower;
}

static void push_key_event(const KeyEvent *event) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_keyboard_lock);
    uint32_t next_head = (g_ring_head + 1U) % KEYBOARD_BUFFER_CAPACITY;
    if (next_head == g_ring_tail) {
        g_dropped_events++;
    } else {
        g_key_ring[g_ring_head] = *event;
        g_ring_head = next_head;
    }
    spinlock_release_irqrestore(&g_keyboard_lock, saved_rflags);
}

void keyboard_process_scancode_byte(uint8_t scancode) {
    if (scancode == SCANCODE_EXTENDED) {
        g_extended_prefix = true;
        return;
    }

    bool is_extended = g_extended_prefix;
    g_extended_prefix = false;

    bool released = (scancode & 0x80U) != 0U;
    uint8_t base_code = (uint8_t)(scancode & 0x7FU);

    if (!is_extended && (base_code == SCANCODE_LEFT_SHIFT || base_code == SCANCODE_RIGHT_SHIFT)) {
        g_shift_held = !released;
    } else if (base_code == SCANCODE_CTRL) {
        g_ctrl_held = !released;
    } else if (!is_extended && base_code == SCANCODE_CAPS_LOCK && !released) {
        g_caps_lock = !g_caps_lock;
    }

    KeyEvent event;
    event.scancode = base_code;
    event.ascii = (!released && !is_extended) ? decode_ascii(base_code) : 0;
    event.pressed = !released;
    event.extended = is_extended;
    event.shift_active = g_shift_held;
    event.ctrl_active = g_ctrl_held;
    event.caps_lock_active = g_caps_lock;

    push_key_event(&event);
}

static void keyboard_irq_handler(const InterruptFrame *frame) {
    (void)frame;
    if ((port_in_u8(PS2_STATUS_PORT) & PS2_STATUS_OUT_FULL) != 0U) {
        uint8_t scancode = port_in_u8(PS2_DATA_PORT);
        keyboard_process_scancode_byte(scancode);
    }
}

DriverStatus keyboard_driver_init(void) {
    memzero(g_key_ring, sizeof(g_key_ring));
    g_ring_head = 0U;
    g_ring_tail = 0U;
    g_dropped_events = 0ULL;
    g_shift_held = false;
    g_ctrl_held = false;
    g_caps_lock = false;
    g_extended_prefix = false;

    uint8_t status = port_in_u8(PS2_STATUS_PORT);
    if (status == 0xFFU) {
        g_keyboard_ready = false;
        driver_registry_record("PS/2 Keyboard", "Input", DRIVER_STATUS_NOT_PRESENT, "i8042 Floating Bus 0xFF");
        return DRIVER_STATUS_NOT_PRESENT;
    }

    /* Flush Any Stale Bytes Pending In The i8042 Output Buffer. */
    for (uint32_t i = 0U; i < PS2_FLUSH_LIMIT; i++) {
        if ((port_in_u8(PS2_STATUS_PORT) & PS2_STATUS_OUT_FULL) == 0U) {
            break;
        }
        (void)port_in_u8(PS2_DATA_PORT);
    }

    if (!idt_register_irq_handler(PS2_IRQ_LINE, keyboard_irq_handler)) {
        g_keyboard_ready = false;
        driver_registry_record("PS/2 Keyboard", "Input", DRIVER_STATUS_INIT_FAILED, "IRQ1 Registration Failed");
        return DRIVER_STATUS_INIT_FAILED;
    }

    pic_unmask_irq(PS2_IRQ_LINE);
    g_keyboard_ready = true;
    driver_registry_record("PS/2 Keyboard", "Input", DRIVER_STATUS_OK, "i8042 Set 1 IRQ1");
    return DRIVER_STATUS_OK;
}

bool keyboard_read_event(KeyEvent *out_event) {
    if (!g_keyboard_ready || out_event == NULL) {
        return false;
    }

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_keyboard_lock);
    bool has_event = (g_ring_head != g_ring_tail);
    if (has_event) {
        *out_event = g_key_ring[g_ring_tail];
        g_ring_tail = (g_ring_tail + 1U) % KEYBOARD_BUFFER_CAPACITY;
    }
    spinlock_release_irqrestore(&g_keyboard_lock, saved_rflags);
    return has_event;
}

bool keyboard_read_char(char *out_char) {
    if (out_char == NULL) {
        return false;
    }

    KeyEvent event;
    while (keyboard_read_event(&event)) {
        if (event.pressed && event.ascii != 0) {
            *out_char = event.ascii;
            return true;
        }
    }
    return false;
}

uint64_t keyboard_get_dropped_count(void) {
    return g_dropped_events;
}

void keyboard_clear_buffer(void) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_keyboard_lock);
    g_ring_head = 0U;
    g_ring_tail = 0U;
    g_dropped_events = 0ULL;
    g_shift_held = false;
    g_ctrl_held = false;
    g_caps_lock = false;
    g_extended_prefix = false;
    spinlock_release_irqrestore(&g_keyboard_lock, saved_rflags);
}
