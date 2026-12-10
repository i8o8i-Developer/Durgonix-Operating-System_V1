#ifndef DOS_KERNEL_TIMER_H
#define DOS_KERNEL_TIMER_H

#include "DeviceDriver.h"

#include <stdint.h>

#define TIMER_FREQUENCY_HZ 100U

typedef void (*TimerTickCallback)(uint64_t current_ticks);

DriverStatus timer_driver_init(uint32_t frequency_hz);
void timer_initialize(uint32_t frequency_hz);
uint64_t timer_get_ticks(void);
uint64_t timer_get_uptime_ms(void);
uint32_t timer_get_frequency_hz(void);
void timer_set_tick_callback(TimerTickCallback callback);
void timer_sleep_ticks(uint64_t ticks_to_wait);

#endif
