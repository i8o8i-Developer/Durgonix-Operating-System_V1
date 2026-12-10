#include "FreestandingRuntime.h"

void *memcpy(void *restrict destination, const void *restrict source, size_t byte_count) {
    uint8_t *dst = (uint8_t *)destination;
    const uint8_t *src = (const uint8_t *)source;

    for (size_t i = 0; i < byte_count; i++) {
        dst[i] = src[i];
    }

    return destination;
}

void *memset(void *destination, int value, size_t byte_count) {
    uint8_t *dst = (uint8_t *)destination;
    uint8_t byte_value = (uint8_t)value;

    for (size_t i = 0; i < byte_count; i++) {
        dst[i] = byte_value;
    }

    return destination;
}

void *memmove(void *destination, const void *source, size_t byte_count) {
    uint8_t *dst = (uint8_t *)destination;
    const uint8_t *src = (const uint8_t *)source;

    if (dst == src || byte_count == 0) {
        return destination;
    }

    if (dst < src) {
        for (size_t i = 0; i < byte_count; i++) {
            dst[i] = src[i];
        }
    } else {
        for (size_t i = byte_count; i > 0; i--) {
            dst[i - 1] = src[i - 1];
        }
    }

    return destination;
}

int memcmp(const void *left_buffer, const void *right_buffer, size_t byte_count) {
    const uint8_t *left = (const uint8_t *)left_buffer;
    const uint8_t *right = (const uint8_t *)right_buffer;

    for (size_t i = 0; i < byte_count; i++) {
        if (left[i] != right[i]) {
            return (left[i] < right[i]) ? -1 : 1;
        }
    }

    return 0;
}

size_t cstr_length(const char *text) {
    if (text == NULL) {
        return 0;
    }

    size_t length = 0;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}
