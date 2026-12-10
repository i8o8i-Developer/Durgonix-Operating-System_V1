#include "RtcClock.h"
#include "PortIO.h"

#include <stdbool.h>
#include <stddef.h>

#define CMOS_ADDR_PORT      0x70U
#define CMOS_DATA_PORT      0x71U
#define RTC_REG_SECONDS     0x00U
#define RTC_REG_MINUTES     0x02U
#define RTC_REG_HOURS       0x04U
#define RTC_REG_DAY         0x07U
#define RTC_REG_MONTH       0x08U
#define RTC_REG_YEAR        0x09U
#define RTC_REG_STATUS_A    0x0AU
#define RTC_REG_STATUS_B    0x0BU
#define RTC_REG_CENTURY     0x32U
#define RTC_UIP_BIT         0x80U
#define RTC_SPIN_LIMIT      100000U

static uint8_t cmos_read_reg(uint8_t reg) {
    port_out_u8(CMOS_ADDR_PORT, reg);
    return port_in_u8(CMOS_DATA_PORT);
}

static bool rtc_wait_update_complete(void) {
    for (uint32_t spin = 0U; spin < RTC_SPIN_LIMIT; spin++) {
        if ((cmos_read_reg(RTC_REG_STATUS_A) & RTC_UIP_BIT) == 0U) {
            return true;
        }
    }
    return false;
}

static uint8_t bcd_to_bin(uint8_t val) {
    return (uint8_t)(((val / 16U) * 10U) + (val & 0x0FU));
}

DriverStatus rtc_read_datetime(RtcDateTime *out_time) {
    if (out_time == NULL) {
        return DRIVER_STATUS_INVALID_ARG;
    }

    uint8_t sec = 0U, min = 0U, hour = 0U, day = 0U, month = 0U, year = 0U, century = 0U;
    uint8_t sec2 = 0U, min2 = 0U, hour2 = 0U, day2 = 0U, month2 = 0U, year2 = 0U, century2 = 0U;

    for (uint32_t attempt = 0U; attempt < 8U; attempt++) {
        if (!rtc_wait_update_complete()) {
            return DRIVER_STATUS_TIMEOUT;
        }
        sec = cmos_read_reg(RTC_REG_SECONDS);
        min = cmos_read_reg(RTC_REG_MINUTES);
        hour = cmos_read_reg(RTC_REG_HOURS);
        day = cmos_read_reg(RTC_REG_DAY);
        month = cmos_read_reg(RTC_REG_MONTH);
        year = cmos_read_reg(RTC_REG_YEAR);
        century = cmos_read_reg(RTC_REG_CENTURY);

        if (!rtc_wait_update_complete()) {
            return DRIVER_STATUS_TIMEOUT;
        }
        sec2 = cmos_read_reg(RTC_REG_SECONDS);
        min2 = cmos_read_reg(RTC_REG_MINUTES);
        hour2 = cmos_read_reg(RTC_REG_HOURS);
        day2 = cmos_read_reg(RTC_REG_DAY);
        month2 = cmos_read_reg(RTC_REG_MONTH);
        year2 = cmos_read_reg(RTC_REG_YEAR);
        century2 = cmos_read_reg(RTC_REG_CENTURY);

        if (sec == sec2 && min == min2 && hour == hour2 &&
            day == day2 && month == month2 && year == year2 && century == century2) {
            break;
        }
    }

    uint8_t reg_b = cmos_read_reg(RTC_REG_STATUS_B);
    bool is_binary = (reg_b & 0x04U) != 0U;
    bool is_24h = (reg_b & 0x02U) != 0U;
    bool pm_flag = (hour & 0x80U) != 0U;
    hour &= 0x7FU;

    if (!is_binary) {
        sec = bcd_to_bin(sec);
        min = bcd_to_bin(min);
        hour = bcd_to_bin(hour);
        day = bcd_to_bin(day);
        month = bcd_to_bin(month);
        year = bcd_to_bin(year);
        century = bcd_to_bin(century);
    }

    if (!is_24h) {
        if (pm_flag && hour < 12U) {
            hour = (uint8_t)(hour + 12U);
        } else if (!pm_flag && hour == 12U) {
            hour = 0U;
        }
    }

    uint16_t base_century = (century >= 19U && century <= 21U) ? (uint16_t)(century * 100U) : 2000U;
    out_time->year = (uint16_t)(base_century + (uint16_t)year);
    out_time->month = month;
    out_time->day = day;
    out_time->hour = hour;
    out_time->minute = min;
    out_time->second = sec;

    if (out_time->month < 1U || out_time->month > 12U ||
        out_time->day < 1U || out_time->day > 31U ||
        out_time->hour > 23U || out_time->minute > 59U || out_time->second > 59U) {
        return DRIVER_STATUS_IO_ERROR;
    }

    return DRIVER_STATUS_OK;
}

DriverStatus rtc_driver_init(void) {
    RtcDateTime now;
    DriverStatus status = rtc_read_datetime(&now);
    driver_registry_record("MC146818 RTC",
                           "Clock",
                           status,
                           (status == DRIVER_STATUS_OK) ? "CMOS 0x70/0x71 Valid Date" : "RTC Read Validation Failed");
    return status;
}
