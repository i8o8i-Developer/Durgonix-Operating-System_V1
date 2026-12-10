#ifndef DOS_KERNEL_KEYBOARD_H
#define DOS_KERNEL_KEYBOARD_H

#include "DeviceDriver.h"

#include <stdbool.h>
#include <stdint.h>

#define KEYBOARD_BUFFER_CAPACITY 64U

typedef struct KeyEvent {
    uint8_t scancode;
    char ascii;
    bool pressed;
    bool extended;
    bool shift_active;
    bool ctrl_active;
    bool caps_lock_active;
} KeyEvent;

DriverStatus keyboard_driver_init(void);
void keyboard_process_scancode_byte(uint8_t scancode);
bool keyboard_read_event(KeyEvent *out_event);
bool keyboard_read_char(char *out_char);
uint64_t keyboard_get_dropped_count(void);
void keyboard_clear_buffer(void);

#endif
