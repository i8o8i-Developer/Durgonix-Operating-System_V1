#ifndef DOS_KERNEL_RTC_CLOCK_H
#define DOS_KERNEL_RTC_CLOCK_H

#include "DeviceDriver.h"

#include <stdint.h>

typedef struct RtcDateTime {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} RtcDateTime;

DriverStatus rtc_driver_init(void);
DriverStatus rtc_read_datetime(RtcDateTime *out_time);

#endif
