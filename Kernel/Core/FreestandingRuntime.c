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

void memzero(void *buffer, size_t byte_count) {
    if (buffer != NULL && byte_count > 0U) {
        (void)memset(buffer, 0, byte_count);
    }
}

size_t cstr_length(const char *text) {
    if (text == NULL) {
        return 0U;
    }

    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    return length;
}

size_t cstr_bounded_length(const char *text, size_t max_chars) {
    if (text == NULL) {
        return 0U;
    }

    size_t length = 0U;
    while (length < max_chars && text[length] != '\0') {
        length++;
    }
    return length;
}

int cstr_compare(const char *left, const char *right) {
    if (left == right) {
        return 0;
    }
    if (left == NULL) {
        return -1;
    }
    if (right == NULL) {
        return 1;
    }

    size_t i = 0U;
    while (left[i] != '\0' && left[i] == right[i]) {
        i++;
    }

    uint8_t left_byte = (uint8_t)left[i];
    uint8_t right_byte = (uint8_t)right[i];
    if (left_byte == right_byte) {
        return 0;
    }
    return (left_byte < right_byte) ? -1 : 1;
}

int cstr_compare_n(const char *left, const char *right, size_t max_chars) {
    if (max_chars == 0U || left == right) {
        return 0;
    }
    if (left == NULL) {
        return -1;
    }
    if (right == NULL) {
        return 1;
    }

    for (size_t i = 0U; i < max_chars; i++) {
        uint8_t left_byte = (uint8_t)left[i];
        uint8_t right_byte = (uint8_t)right[i];
        if (left_byte != right_byte) {
            return (left_byte < right_byte) ? -1 : 1;
        }
        if (left_byte == 0U) {
            return 0;
        }
    }

    return 0;
}

bool cstr_copy_bounded(char *destination, const char *source, size_t destination_capacity) {
    if (destination == NULL || source == NULL || destination_capacity == 0U) {
        return false;
    }

    size_t i = 0U;
    while (i + 1U < destination_capacity && source[i] != '\0') {
        destination[i] = source[i];
        i++;
    }
    destination[i] = '\0';

    return source[i] == '\0';
}
