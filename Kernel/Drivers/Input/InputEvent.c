#include "InputEvent.h"
#include "CpuControl.h"
#include "FreestandingRuntime.h"
#include "Keyboard.h"
#include "Serial.h"
#include "Spinlock.h"
#include "Timer.h"

#include <stddef.h>

#define INPUT_EVENT_QUEUE_CAP 64U

static DosInputEvent g_event_queue[INPUT_EVENT_QUEUE_CAP];
static uint32_t g_ev_head = 0U;
static uint32_t g_ev_tail = 0U;
static Spinlock g_ev_lock = SPINLOCK_INIT;

void input_event_initialize(void) {
    uint64_t saved = spinlock_acquire_irqsave(&g_ev_lock);
    memzero(g_event_queue, sizeof(g_event_queue));
    g_ev_head = 0U;
    g_ev_tail = 0U;
    spinlock_release_irqrestore(&g_ev_lock, saved);
}

void input_event_clear(void) {
    input_event_initialize();
}

void input_event_push(const DosInputEvent *event) {
    if (event == NULL || event->type == DOS_INPUT_NONE) {
        return;
    }

    uint64_t saved = spinlock_acquire_irqsave(&g_ev_lock);
    uint32_t next_head = (g_ev_head + 1U) % INPUT_EVENT_QUEUE_CAP;
    if (next_head != g_ev_tail) {
        g_event_queue[g_ev_head] = *event;
        g_ev_head = next_head;
    }
    spinlock_release_irqrestore(&g_ev_lock, saved);
}

static bool pop_queued_event(DosInputEvent *out_event) {
    uint64_t saved = spinlock_acquire_irqsave(&g_ev_lock);
    bool has = (g_ev_head != g_ev_tail);
    if (has) {
        *out_event = g_event_queue[g_ev_tail];
        g_ev_tail = (g_ev_tail + 1U) % INPUT_EVENT_QUEUE_CAP;
    }
    spinlock_release_irqrestore(&g_ev_lock, saved);
    return has;
}

static bool try_pop_hardware_event(DosInputEvent *out_event) {
    if (pop_queued_event(out_event)) {
        return true;
    }

    KeyEvent kev;
    while (keyboard_read_event(&kev)) {
        if (kev.pressed && kev.ascii != 0) {
            memzero(out_event, sizeof(*out_event));
            out_event->type = DOS_INPUT_KEY;
            out_event->ascii = (uint8_t)kev.ascii;
            out_event->scancode = kev.scancode;
            out_event->pressed = 1U;
            return true;
        }
    }

    char serial_ch = 0;
    if (serial_try_read_char(&serial_ch)) {
        if (serial_ch == '\r') {
            serial_ch = '\n';
        }
        memzero(out_event, sizeof(*out_event));
        out_event->type = DOS_INPUT_KEY;
        out_event->ascii = (uint8_t)serial_ch;
        out_event->scancode = 0U;
        out_event->pressed = 1U;
        return true;
    }

    return false;
}

bool input_event_poll(DosInputEvent *out_event, uint64_t timeout_ms) {
    if (out_event == NULL) {
        return false;
    }

    if (try_pop_hardware_event(out_event)) {
        return true;
    }

    if (timeout_ms == 0ULL) {
        return false;
    }

    uint64_t start_ms = timer_get_uptime_ms();
    uint64_t saved = cpu_save_and_disable_interrupts();
    for (;;) {
        if (try_pop_hardware_event(out_event)) {
            cpu_restore_interrupts(saved);
            return true;
        }
        if ((timer_get_uptime_ms() - start_ms) >= timeout_ms) {
            cpu_restore_interrupts(saved);
            return false;
        }
        cpu_enable_interrupts();
        cpu_halt_once();
        cpu_disable_interrupts();
    }
}
