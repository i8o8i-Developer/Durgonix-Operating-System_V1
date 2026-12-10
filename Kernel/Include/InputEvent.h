#ifndef DOS_KERNEL_INPUT_EVENT_H
#define DOS_KERNEL_INPUT_EVENT_H

#include <stdbool.h>
#include <stdint.h>

#define DOS_INPUT_NONE         0U
#define DOS_INPUT_KEY          1U
#define DOS_INPUT_MOUSE_MOVE   2U
#define DOS_INPUT_MOUSE_BUTTON 3U

typedef struct DosInputEvent {
    uint32_t type;
    int32_t dx;
    int32_t dy;
    int32_t x;
    int32_t y;
    uint8_t ascii;
    uint8_t scancode;
    uint8_t pressed;
    uint8_t buttons;
} DosInputEvent;

void input_event_initialize(void);
void input_event_push(const DosInputEvent *event);
bool input_event_poll(DosInputEvent *out_event, uint64_t timeout_ms);
void input_event_clear(void);

#endif
