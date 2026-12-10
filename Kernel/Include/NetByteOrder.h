#ifndef DOS_KERNEL_NET_BYTE_ORDER_H
#define DOS_KERNEL_NET_BYTE_ORDER_H

#include <stddef.h>
#include <stdint.h>

#define NET_IPV4(a, b, c, d) \
    ((((uint32_t)(a) & 0xFFU) << 24U) | \
     (((uint32_t)(b) & 0xFFU) << 16U) | \
     (((uint32_t)(c) & 0xFFU) << 8U)  | \
     ((uint32_t)(d) & 0xFFU))

static inline uint16_t net_bswap16(uint16_t value) {
    return (uint16_t)(((value & 0x00FFU) << 8U) | ((value & 0xFF00U) >> 8U));
}

static inline uint32_t net_bswap32(uint32_t value) {
    return ((value & 0x000000FFU) << 24U) |
           ((value & 0x0000FF00U) << 8U)  |
           ((value & 0x00FF0000U) >> 8U)  |
           ((value & 0xFF000000U) >> 24U);
}

static inline uint16_t net_htons(uint16_t host) {
    return net_bswap16(host);
}

static inline uint16_t net_ntohs(uint16_t net) {
    return net_bswap16(net);
}

static inline uint32_t net_htonl(uint32_t host) {
    return net_bswap32(host);
}

static inline uint32_t net_ntohl(uint32_t net) {
    return net_bswap32(net);
}

static inline uint32_t net_checksum_accumulate(uint32_t sum, const void *data, size_t len) {
    const uint8_t *bytes = (const uint8_t *)data;
    size_t idx = 0U;
    while ((idx + 1U) < len) {
        uint16_t word = (uint16_t)(((uint16_t)bytes[idx] << 8U) | (uint16_t)bytes[idx + 1U]);
        sum += (uint32_t)word;
        idx += 2U;
    }
    if (idx < len) {
        sum += ((uint32_t)bytes[idx] << 8U);
    }
    return sum;
}

static inline uint16_t net_checksum_finalize(uint32_t sum) {
    while ((sum >> 16U) != 0U) {
        sum = (sum & 0xFFFFU) + (sum >> 16U);
    }
    return (uint16_t)(~sum & 0xFFFFU);
}

static inline uint16_t net_internet_checksum(const void *data, size_t len) {
    return net_checksum_finalize(net_checksum_accumulate(0U, data, len));
}

#endif
