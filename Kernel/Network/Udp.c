#include "Udp.h"
#include "Ethernet.h"
#include "FreestandingRuntime.h"
#include "Ipv4.h"
#include "NetByteOrder.h"
#include "Spinlock.h"
#include "Timer.h"

#include <stddef.h>

#define UDP_MAX_BINDINGS   8U
#define UDP_RX_QUEUE_DEPTH 4U

typedef struct __attribute__((packed)) UdpHeader {
    uint16_t src_port_be;
    uint16_t dst_port_be;
    uint16_t length_be;
    uint16_t checksum_be;
} UdpHeader;

typedef struct UdpDatagramSlot {
    bool used;
    uint32_t src_ip;
    uint16_t src_port;
    size_t length;
    uint8_t data[UDP_MAX_PAYLOAD_BYTES];
} UdpDatagramSlot;

typedef struct UdpBinding {
    bool in_use;
    uint16_t local_port;
    UdpDatagramSlot queue[UDP_RX_QUEUE_DEPTH];
    uint32_t head;
    uint32_t tail;
} UdpBinding;

static UdpBinding g_udp_bindings[UDP_MAX_BINDINGS];
static uint16_t g_udp_next_ephemeral = 49152U;
static Spinlock g_udp_lock = SPINLOCK_INIT;

void udp_initialize(void) {
    memzero(g_udp_bindings, sizeof(g_udp_bindings));
    g_udp_next_ephemeral = 49152U;
}

static int find_binding_index(uint16_t local_port) {
    for (uint32_t i = 0U; i < UDP_MAX_BINDINGS; i++) {
        if (g_udp_bindings[i].in_use && g_udp_bindings[i].local_port == local_port) {
            return (int)i;
        }
    }
    return -1;
}

uint16_t udp_allocate_ephemeral_port(void) {
    for (uint32_t attempt = 0U; attempt < 16384U; attempt++) {
        uint16_t candidate = g_udp_next_ephemeral++;
        if (g_udp_next_ephemeral < 49152U) {
            g_udp_next_ephemeral = 49152U;
        }
        if (find_binding_index(candidate) < 0) {
            return candidate;
        }
    }
    return 50000U;
}

bool udp_bind(uint16_t local_port) {
    if (local_port == 0U || find_binding_index(local_port) >= 0) {
        return false;
    }
    for (uint32_t i = 0U; i < UDP_MAX_BINDINGS; i++) {
        if (!g_udp_bindings[i].in_use) {
            memzero(&g_udp_bindings[i], sizeof(g_udp_bindings[i]));
            g_udp_bindings[i].in_use = true;
            g_udp_bindings[i].local_port = local_port;
            return true;
        }
    }
    return false;
}

void udp_unbind(uint16_t local_port) {
    int idx = find_binding_index(local_port);
    if (idx >= 0) {
        memzero(&g_udp_bindings[idx], sizeof(g_udp_bindings[idx]));
    }
}

static uint16_t compute_udp_checksum(uint32_t src_ip,
                                     uint32_t dst_ip,
                                     const uint8_t *udp_segment,
                                     size_t udp_len) {
    uint32_t sum = 0U;
    uint32_t src_be = net_htonl(src_ip);
    uint32_t dst_be = net_htonl(dst_ip);
    uint16_t proto_len[2];
    proto_len[0] = net_htons((uint16_t)IP_PROTO_UDP);
    proto_len[1] = net_htons((uint16_t)udp_len);

    sum = net_checksum_accumulate(sum, &src_be, sizeof(src_be));
    sum = net_checksum_accumulate(sum, &dst_be, sizeof(dst_be));
    sum = net_checksum_accumulate(sum, proto_len, sizeof(proto_len));
    sum = net_checksum_accumulate(sum, udp_segment, udp_len);
    uint16_t result = net_checksum_finalize(sum);
    return (result == 0U) ? 0xFFFFU : result;
}

DriverStatus udp_send(uint16_t src_port,
                      uint32_t dst_ip,
                      uint16_t dst_port,
                      const void *payload,
                      size_t payload_len) {
    if (dst_port == 0U || (payload == NULL && payload_len > 0U) || payload_len > UDP_MAX_PAYLOAD_BYTES) {
        return DRIVER_STATUS_INVALID_ARG;
    }

    uint8_t segment[sizeof(UdpHeader) + UDP_MAX_PAYLOAD_BYTES];
    size_t total_len = sizeof(UdpHeader) + payload_len;
    UdpHeader *hdr = (UdpHeader *)(void *)segment;
    hdr->src_port_be = net_htons(src_port);
    hdr->dst_port_be = net_htons(dst_port);
    hdr->length_be = net_htons((uint16_t)total_len);
    hdr->checksum_be = 0U;

    if (payload_len > 0U) {
        memcpy(segment + sizeof(UdpHeader), payload, payload_len);
    }

    NetConfig cfg;
    ipv4_get_config(&cfg);
    hdr->checksum_be = net_htons(compute_udp_checksum(cfg.local_ip, dst_ip, segment, total_len));

    return ipv4_send_packet(dst_ip, IP_PROTO_UDP, segment, total_len);
}

void udp_handle_packet(uint32_t src_ip, uint32_t dst_ip, const uint8_t *payload, size_t len) {
    (void)dst_ip;
    if (payload == NULL || len < sizeof(UdpHeader)) {
        return;
    }

    const UdpHeader *hdr = (const UdpHeader *)(const void *)payload;
    uint16_t udp_len = net_ntohs(hdr->length_be);
    if (udp_len < sizeof(UdpHeader) || (size_t)udp_len > len) {
        return;
    }

    uint16_t dst_port = net_ntohs(hdr->dst_port_be);
    uint16_t src_port = net_ntohs(hdr->src_port_be);
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_udp_lock);
    int idx = find_binding_index(dst_port);
    if (idx < 0) {
        spinlock_release_irqrestore(&g_udp_lock, saved_rflags);
        return;
    }

    UdpBinding *binding = &g_udp_bindings[idx];
    uint32_t next_head = (binding->head + 1U) % UDP_RX_QUEUE_DEPTH;
    if (binding->queue[binding->head].used) {
        spinlock_release_irqrestore(&g_udp_lock, saved_rflags);
        return;
    }

    size_t data_len = (size_t)udp_len - sizeof(UdpHeader);
    if (data_len > UDP_MAX_PAYLOAD_BYTES) {
        data_len = UDP_MAX_PAYLOAD_BYTES;
    }

    UdpDatagramSlot *slot = &binding->queue[binding->head];
    slot->used = true;
    slot->src_ip = src_ip;
    slot->src_port = src_port;
    slot->length = data_len;
    if (data_len > 0U) {
        memcpy(slot->data, payload + sizeof(UdpHeader), data_len);
    }
    binding->head = next_head;
    spinlock_release_irqrestore(&g_udp_lock, saved_rflags);
}

int64_t udp_recv(uint16_t local_port,
                 void *out_buf,
                 size_t max_len,
                 uint32_t *out_src_ip,
                 uint16_t *out_src_port,
                 uint64_t timeout_ms) {
    if (out_buf == NULL || max_len == 0U) {
        return -1LL;
    }
    int idx = find_binding_index(local_port);
    if (idx < 0) {
        return -1LL;
    }

    UdpBinding *binding = &g_udp_bindings[idx];
    uint64_t start_ms = timer_get_uptime_ms();

    for (;;) {
        ethernet_poll();
        uint64_t saved_rflags = spinlock_acquire_irqsave(&g_udp_lock);
        if (binding->queue[binding->tail].used) {
            UdpDatagramSlot *slot = &binding->queue[binding->tail];
            size_t copy_len = (slot->length < max_len) ? slot->length : max_len;
            if (copy_len > 0U) {
                memcpy(out_buf, slot->data, copy_len);
            }
            if (out_src_ip != NULL) {
                *out_src_ip = slot->src_ip;
            }
            if (out_src_port != NULL) {
                *out_src_port = slot->src_port;
            }
            slot->used = false;
            binding->tail = (binding->tail + 1U) % UDP_RX_QUEUE_DEPTH;
            spinlock_release_irqrestore(&g_udp_lock, saved_rflags);
            return (int64_t)copy_len;
        }
        spinlock_release_irqrestore(&g_udp_lock, saved_rflags);
        if ((timer_get_uptime_ms() - start_ms) >= timeout_ms) {
            return -5LL; /* Timeout / No Data */
        }
        net_delay_or_poll_step();
    }
}
