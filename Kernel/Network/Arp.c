#include "Arp.h"
#include "Ethernet.h"
#include "FreestandingRuntime.h"
#include "Ipv4.h"
#include "NetByteOrder.h"
#include "Timer.h"

#include <stddef.h>

#define ARP_CACHE_SIZE  16U
#define ARP_HTYPE_ETH   1U
#define ARP_OP_REQUEST  1U
#define ARP_OP_REPLY    2U

typedef struct __attribute__((packed)) ArpPacket {
    uint16_t htype_be;
    uint16_t ptype_be;
    uint8_t hlen;
    uint8_t plen;
    uint16_t opcode_be;
    uint8_t sha[NET_MAC_ADDR_LEN];
    uint32_t spa_be;
    uint8_t tha[NET_MAC_ADDR_LEN];
    uint32_t tpa_be;
} ArpPacket;

typedef struct ArpCacheEntry {
    bool valid;
    uint32_t ip;
    uint8_t mac[NET_MAC_ADDR_LEN];
} ArpCacheEntry;

static ArpCacheEntry g_arp_cache[ARP_CACHE_SIZE];
static uint32_t g_arp_next_evict = 0U;

void arp_initialize(void) {
    memzero(g_arp_cache, sizeof(g_arp_cache));
    g_arp_next_evict = 0U;
}

static bool arp_lookup(uint32_t ip, uint8_t out_mac[NET_MAC_ADDR_LEN]) {
    for (uint32_t i = 0U; i < ARP_CACHE_SIZE; i++) {
        if (g_arp_cache[i].valid && g_arp_cache[i].ip == ip) {
            memcpy(out_mac, g_arp_cache[i].mac, NET_MAC_ADDR_LEN);
            return true;
        }
    }
    return false;
}

static void arp_insert(uint32_t ip, const uint8_t mac[NET_MAC_ADDR_LEN]) {
    for (uint32_t i = 0U; i < ARP_CACHE_SIZE; i++) {
        if (g_arp_cache[i].valid && g_arp_cache[i].ip == ip) {
            memcpy(g_arp_cache[i].mac, mac, NET_MAC_ADDR_LEN);
            return;
        }
    }
    for (uint32_t i = 0U; i < ARP_CACHE_SIZE; i++) {
        if (!g_arp_cache[i].valid) {
            g_arp_cache[i].valid = true;
            g_arp_cache[i].ip = ip;
            memcpy(g_arp_cache[i].mac, mac, NET_MAC_ADDR_LEN);
            return;
        }
    }
    g_arp_cache[g_arp_next_evict].valid = true;
    g_arp_cache[g_arp_next_evict].ip = ip;
    memcpy(g_arp_cache[g_arp_next_evict].mac, mac, NET_MAC_ADDR_LEN);
    g_arp_next_evict = (g_arp_next_evict + 1U) % ARP_CACHE_SIZE;
}

void arp_handle_packet(const uint8_t *payload, size_t len) {
    if (payload == NULL || len < sizeof(ArpPacket)) {
        return;
    }

    const ArpPacket *pkt = (const ArpPacket *)(const void *)payload;
    if (net_ntohs(pkt->htype_be) != ARP_HTYPE_ETH ||
        net_ntohs(pkt->ptype_be) != ETH_TYPE_IPV4 ||
        pkt->hlen != NET_MAC_ADDR_LEN ||
        pkt->plen != 4U) {
        return;
    }

    uint32_t sender_ip = net_ntohl(pkt->spa_be);
    uint32_t target_ip = net_ntohl(pkt->tpa_be);
    arp_insert(sender_ip, pkt->sha);

    NetConfig cfg;
    ipv4_get_config(&cfg);
    if (net_ntohs(pkt->opcode_be) == ARP_OP_REQUEST && target_ip == cfg.local_ip) {
        NetDevice *dev = net_device_get_primary();
        if (dev == NULL) {
            return;
        }
        ArpPacket reply;
        reply.htype_be = net_htons(ARP_HTYPE_ETH);
        reply.ptype_be = net_htons(ETH_TYPE_IPV4);
        reply.hlen = NET_MAC_ADDR_LEN;
        reply.plen = 4U;
        reply.opcode_be = net_htons(ARP_OP_REPLY);
        memcpy(reply.sha, dev->mac_addr, NET_MAC_ADDR_LEN);
        reply.spa_be = net_htonl(cfg.local_ip);
        memcpy(reply.tha, pkt->sha, NET_MAC_ADDR_LEN);
        reply.tpa_be = pkt->spa_be;
        (void)ethernet_send_frame(pkt->sha, ETH_TYPE_ARP, &reply, sizeof(reply));
    }
}

bool arp_resolve(uint32_t target_ip, uint8_t out_mac[NET_MAC_ADDR_LEN], uint64_t timeout_ms) {
    if (out_mac == NULL) {
        return false;
    }
    if (target_ip == 0xFFFFFFFFU) {
        memset(out_mac, 0xFF, NET_MAC_ADDR_LEN);
        return true;
    }
    if (arp_lookup(target_ip, out_mac)) {
        return true;
    }

    NetDevice *dev = net_device_get_primary();
    if (dev == NULL || !dev->link_up) {
        return false;
    }

    NetConfig cfg;
    ipv4_get_config(&cfg);

    static const uint8_t BROADCAST_MAC[NET_MAC_ADDR_LEN] = {0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU};
    ArpPacket req;
    req.htype_be = net_htons(ARP_HTYPE_ETH);
    req.ptype_be = net_htons(ETH_TYPE_IPV4);
    req.hlen = NET_MAC_ADDR_LEN;
    req.plen = 4U;
    req.opcode_be = net_htons(ARP_OP_REQUEST);
    memcpy(req.sha, dev->mac_addr, NET_MAC_ADDR_LEN);
    req.spa_be = net_htonl(cfg.local_ip);
    memzero(req.tha, NET_MAC_ADDR_LEN);
    req.tpa_be = net_htonl(target_ip);

    uint64_t start_ms = timer_get_uptime_ms();
    uint64_t last_send_ms = start_ms;
    (void)ethernet_send_frame(BROADCAST_MAC, ETH_TYPE_ARP, &req, sizeof(req));

    for (;;) {
        ethernet_poll();
        if (arp_lookup(target_ip, out_mac)) {
            return true;
        }
        uint64_t now_ms = timer_get_uptime_ms();
        if ((now_ms - start_ms) >= timeout_ms) {
            return false;
        }
        if ((now_ms - last_send_ms) >= 250ULL) {
            last_send_ms = now_ms;
            (void)ethernet_send_frame(BROADCAST_MAC, ETH_TYPE_ARP, &req, sizeof(req));
        }
        net_delay_or_poll_step();
    }
}
