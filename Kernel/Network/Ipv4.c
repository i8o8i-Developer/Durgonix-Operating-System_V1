#include "Ipv4.h"
#include "Arp.h"
#include "Ethernet.h"
#include "FreestandingRuntime.h"
#include "NetByteOrder.h"
#include "Tcp.h"
#include "Timer.h"
#include "Udp.h"

#include <stddef.h>

#define IPV4_DEFAULT_TTL 64U
#define ICMP_TYPE_ECHO_REPLY   0U
#define ICMP_TYPE_ECHO_REQUEST 8U

typedef struct __attribute__((packed)) Ipv4Header {
    uint8_t ver_ihl;
    uint8_t tos;
    uint16_t total_len_be;
    uint16_t id_be;
    uint16_t flags_frag_be;
    uint8_t ttl;
    uint8_t protocol;
    uint16_t hdr_checksum_be;
    uint32_t src_ip_be;
    uint32_t dst_ip_be;
} Ipv4Header;

typedef struct __attribute__((packed)) IcmpEchoHeader {
    uint8_t type;
    uint8_t code;
    uint16_t checksum_be;
    uint16_t id_be;
    uint16_t seq_be;
} IcmpEchoHeader;

static NetConfig g_net_cfg;
static uint16_t g_next_ip_id = 1U;
static volatile bool g_ping_reply_received = false;
static uint16_t g_ping_expected_id = 0U;
static uint16_t g_ping_expected_seq = 0U;
static uint32_t g_ping_expected_src = 0U;

void ipv4_initialize(void) {
    g_net_cfg.local_ip = NET_IPV4(10U, 0U, 2U, 15U);
    g_net_cfg.subnet_mask = NET_IPV4(255U, 255U, 255U, 0U);
    g_net_cfg.gateway_ip = NET_IPV4(10U, 0U, 2U, 2U);
    g_net_cfg.dns_ip = NET_IPV4(10U, 0U, 2U, 3U);
    g_net_cfg.dns_port = 53U;
    arp_initialize();
}

void ipv4_get_config(NetConfig *out_cfg) {
    if (out_cfg != NULL) {
        *out_cfg = g_net_cfg;
    }
}

void ipv4_set_dns_server(uint32_t dns_ip, uint16_t dns_port) {
    g_net_cfg.dns_ip = dns_ip;
    g_net_cfg.dns_port = (dns_port != 0U) ? dns_port : 53U;
}

DriverStatus ipv4_send_packet(uint32_t dst_ip, uint8_t protocol, const void *payload, size_t payload_len) {
    if (payload == NULL && payload_len > 0U) {
        return DRIVER_STATUS_INVALID_ARG;
    }
    if ((sizeof(Ipv4Header) + payload_len) > NET_MTU_DEFAULT) {
        return DRIVER_STATUS_INVALID_ARG;
    }

    uint32_t next_hop = dst_ip;
    if (dst_ip != 0xFFFFFFFFU &&
        (dst_ip & g_net_cfg.subnet_mask) != (g_net_cfg.local_ip & g_net_cfg.subnet_mask)) {
        next_hop = g_net_cfg.gateway_ip;
    }

    uint8_t next_mac[NET_MAC_ADDR_LEN];
    if (!arp_resolve(next_hop, next_mac, 2000ULL)) {
        return DRIVER_STATUS_TIMEOUT;
    }

    uint8_t packet[NET_MTU_DEFAULT];
    Ipv4Header *hdr = (Ipv4Header *)(void *)packet;
    memzero(hdr, sizeof(*hdr));
    hdr->ver_ihl = 0x45U;
    hdr->tos = 0U;
    hdr->total_len_be = net_htons((uint16_t)(sizeof(Ipv4Header) + payload_len));
    hdr->id_be = net_htons(g_next_ip_id++);
    hdr->flags_frag_be = net_htons(0x4000U); /* Don't Fragment */
    hdr->ttl = IPV4_DEFAULT_TTL;
    hdr->protocol = protocol;
    hdr->src_ip_be = net_htonl(g_net_cfg.local_ip);
    hdr->dst_ip_be = net_htonl(dst_ip);
    hdr->hdr_checksum_be = net_htons(net_internet_checksum(hdr, sizeof(*hdr)));

    if (payload_len > 0U) {
        memcpy(packet + sizeof(Ipv4Header), payload, payload_len);
    }

    return ethernet_send_frame(next_mac, ETH_TYPE_IPV4, packet, sizeof(Ipv4Header) + payload_len);
}

static void handle_icmp(uint32_t src_ip, const uint8_t *payload, size_t len) {
    if (len < sizeof(IcmpEchoHeader)) {
        return;
    }
    const IcmpEchoHeader *icmp = (const IcmpEchoHeader *)(const void *)payload;
    uint16_t id = net_ntohs(icmp->id_be);
    uint16_t seq = net_ntohs(icmp->seq_be);

    if (icmp->type == ICMP_TYPE_ECHO_REPLY &&
        src_ip == g_ping_expected_src &&
        id == g_ping_expected_id &&
        seq == g_ping_expected_seq) {
        g_ping_reply_received = true;
    } else if (icmp->type == ICMP_TYPE_ECHO_REQUEST && len <= 128U) {
        uint8_t reply[128];
        memcpy(reply, payload, len);
        IcmpEchoHeader *rhdr = (IcmpEchoHeader *)(void *)reply;
        rhdr->type = ICMP_TYPE_ECHO_REPLY;
        rhdr->code = 0U;
        rhdr->checksum_be = 0U;
        rhdr->checksum_be = net_htons(net_internet_checksum(reply, len));
        (void)ipv4_send_packet(src_ip, IP_PROTO_ICMP, reply, len);
    }
}

void ipv4_handle_packet(const uint8_t *payload, size_t len) {
    if (payload == NULL || len < sizeof(Ipv4Header)) {
        return;
    }

    const Ipv4Header *hdr = (const Ipv4Header *)(const void *)payload;
    if ((hdr->ver_ihl >> 4U) != 4U) {
        return;
    }
    uint8_t ihl_bytes = (uint8_t)((hdr->ver_ihl & 0x0FU) * 4U);
    if (ihl_bytes < sizeof(Ipv4Header) || (size_t)ihl_bytes > len) {
        return;
    }

    uint16_t total_len = net_ntohs(hdr->total_len_be);
    if (total_len < ihl_bytes || (size_t)total_len > len) {
        return;
    }
    if (net_internet_checksum(payload, ihl_bytes) != 0U) {
        return;
    }

    uint32_t dst_ip = net_ntohl(hdr->dst_ip_be);
    if (dst_ip != g_net_cfg.local_ip && dst_ip != 0xFFFFFFFFU) {
        return;
    }

    uint32_t src_ip = net_ntohl(hdr->src_ip_be);
    const uint8_t *l4_payload = payload + ihl_bytes;
    size_t l4_len = (size_t)(total_len - ihl_bytes);

    if (hdr->protocol == IP_PROTO_ICMP) {
        handle_icmp(src_ip, l4_payload, l4_len);
    } else if (hdr->protocol == IP_PROTO_UDP) {
        udp_handle_packet(src_ip, dst_ip, l4_payload, l4_len);
    } else if (hdr->protocol == IP_PROTO_TCP) {
        tcp_handle_packet(src_ip, dst_ip, l4_payload, l4_len);
    }
}

bool ipv4_ping(uint32_t target_ip, uint64_t timeout_ms, uint32_t *out_rtt_ms) {
    static uint16_t s_ping_seq = 1U;
    uint8_t packet[sizeof(IcmpEchoHeader) + 16U];
    IcmpEchoHeader *hdr = (IcmpEchoHeader *)(void *)packet;

    g_ping_expected_id = 0x444FU;
    g_ping_expected_seq = s_ping_seq++;
    g_ping_expected_src = target_ip;
    g_ping_reply_received = false;

    hdr->type = ICMP_TYPE_ECHO_REQUEST;
    hdr->code = 0U;
    hdr->checksum_be = 0U;
    hdr->id_be = net_htons(g_ping_expected_id);
    hdr->seq_be = net_htons(g_ping_expected_seq);
    for (size_t i = 0U; i < 16U; i++) {
        packet[sizeof(IcmpEchoHeader) + i] = (uint8_t)('a' + (i % 26U));
    }
    hdr->checksum_be = net_htons(net_internet_checksum(packet, sizeof(packet)));

    uint64_t start_ms = timer_get_uptime_ms();
    if (ipv4_send_packet(target_ip, IP_PROTO_ICMP, packet, sizeof(packet)) != DRIVER_STATUS_OK) {
        return false;
    }

    for (;;) {
        ethernet_poll();
        if (g_ping_reply_received) {
            if (out_rtt_ms != NULL) {
                *out_rtt_ms = (uint32_t)(timer_get_uptime_ms() - start_ms);
            }
            return true;
        }
        if ((timer_get_uptime_ms() - start_ms) >= timeout_ms) {
            return false;
        }
        net_delay_or_poll_step();
    }
}
