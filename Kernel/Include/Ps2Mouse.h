#ifndef DOS_KERNEL_PS2_MOUSE_H
#define DOS_KERNEL_PS2_MOUSE_H

#include "DeviceDriver.h"

#include <stdint.h>

DriverStatus ps2_mouse_driver_init(void);
void ps2_mouse_process_byte(uint8_t byte_val);
void ps2_mouse_get_position(int32_t *out_x, int32_t *out_y, uint8_t *out_buttons);

#endif
