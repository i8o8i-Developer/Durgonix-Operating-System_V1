#include "Timer.h"
#include "CpuControl.h"
#include "Idt.h"
#include "Panic.h"
#include "Pic.h"
#include "PortIO.h"
#include "Serial.h"

#include <stddef.h>

#define PIT_BASE_FREQUENCY_HZ 1193182U
#define PIT_CHANNEL0_DATA     0x40U
#define PIT_COMMAND_PORT      0x43U
#define PIT_CMD_CH0_MODE3     0x36U
#define PIT_TIMER_IRQ         0U

static volatile uint64_t g_timer_ticks = 0ULL;
static uint32_t g_timer_frequency_hz = TIMER_FREQUENCY_HZ;
static TimerTickCallback g_tick_callback = NULL;

static void timer_irq_handler(const InterruptFrame *frame) {
    (void)frame;
    g_timer_ticks++;

    if (g_tick_callback != NULL) {
        g_tick_callback(g_timer_ticks);
    }
}

DriverStatus timer_driver_init(uint32_t frequency_hz) {
    if (frequency_hz == 0U || frequency_hz > PIT_BASE_FREQUENCY_HZ) {
        driver_registry_record("8254 PIT", "Timer", DRIVER_STATUS_INVALID_ARG, "Frequency Out Of Range");
        return DRIVER_STATUS_INVALID_ARG;
    }

    uint32_t divisor = PIT_BASE_FREQUENCY_HZ / frequency_hz;
    if (divisor == 0U || divisor > 0xFFFFU) {
        driver_registry_record("8254 PIT", "Timer", DRIVER_STATUS_INVALID_ARG, "Divisor Out Of 16-Bit Range");
        return DRIVER_STATUS_INVALID_ARG;
    }

    g_timer_ticks = 0ULL;
    g_timer_frequency_hz = frequency_hz;

    if (!idt_register_irq_handler(PIT_TIMER_IRQ, timer_irq_handler)) {
        driver_registry_record("8254 PIT", "Timer", DRIVER_STATUS_INIT_FAILED, "IRQ0 Registration Failed");
        return DRIVER_STATUS_INIT_FAILED;
    }

    port_out_u8(PIT_COMMAND_PORT, PIT_CMD_CH0_MODE3);
    port_out_u8(PIT_CHANNEL0_DATA, (uint8_t)(divisor & 0xFFU));
    port_out_u8(PIT_CHANNEL0_DATA, (uint8_t)((divisor >> 8U) & 0xFFU));

    pic_unmask_irq(PIT_TIMER_IRQ);

    serial_write_string("[DOS TIMER] PIT Configured At ");
    serial_write_dec_u64((uint64_t)g_timer_frequency_hz);
    serial_write_string(" Hz (Divisor=");
    serial_write_dec_u64((uint64_t)divisor);
    serial_write_line(")");

    driver_registry_record("8254 PIT", "Timer", DRIVER_STATUS_OK, "100 Hz Channel 0 IRQ0");
    return DRIVER_STATUS_OK;
}

void timer_initialize(uint32_t frequency_hz) {
    DriverStatus status = timer_driver_init(frequency_hz);
    if (status != DRIVER_STATUS_OK) {
        KERNEL_PANIC("PIT Timer Initialization Failed");
    }
}

uint64_t timer_get_ticks(void) {
    return g_timer_ticks;
}

uint64_t timer_get_uptime_ms(void) {
    return (g_timer_ticks * 1000ULL) / (uint64_t)g_timer_frequency_hz;
}

uint32_t timer_get_frequency_hz(void) {
    return g_timer_frequency_hz;
}

void timer_set_tick_callback(TimerTickCallback callback) {
    g_tick_callback = callback;
}

void timer_sleep_ticks(uint64_t ticks_to_wait) {
    uint64_t target = g_timer_ticks + ticks_to_wait;
    while (g_timer_ticks < target) {
        cpu_halt_once();
    }
}
