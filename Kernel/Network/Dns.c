#include "Dns.h"
#include "FreestandingRuntime.h"
#include "Ipv4.h"
#include "NetByteOrder.h"
#include "Udp.h"

#include <stddef.h>

#define DNS_TYPE_A     1U
#define DNS_CLASS_IN   1U
#define DNS_MAX_PACKET 512U

typedef struct __attribute__((packed)) DnsHeader {
    uint16_t id_be;
    uint16_t flags_be;
    uint16_t qdcount_be;
    uint16_t ancount_be;
    uint16_t nscount_be;
    uint16_t arcount_be;
} DnsHeader;

static bool encode_dns_qname(const char *hostname, uint8_t *out_buf, size_t cap, size_t *out_len) {
    size_t in_idx = 0U;
    size_t out_idx = 0U;

    while (hostname[in_idx] != '\0') {
        size_t label_start = in_idx;
        while (hostname[in_idx] != '\0' && hostname[in_idx] != '.') {
            in_idx++;
        }
        size_t label_len = in_idx - label_start;
        if (label_len == 0U || label_len > 63U || (out_idx + 1U + label_len) >= cap) {
            return false;
        }
        out_buf[out_idx++] = (uint8_t)label_len;
        memcpy(out_buf + out_idx, hostname + label_start, label_len);
        out_idx += label_len;

        if (hostname[in_idx] == '.') {
            in_idx++;
        }
    }

    if (out_idx >= cap) {
        return false;
    }
    out_buf[out_idx++] = 0U;
    *out_len = out_idx;
    return true;
}

static size_t skip_dns_name(const uint8_t *pkt, size_t pkt_len, size_t offset) {
    while (offset < pkt_len) {
        uint8_t len = pkt[offset];
        if (len == 0U) {
            return offset + 1U;
        }
        if ((len & 0xC0U) == 0xC0U) {
            return (offset + 2U <= pkt_len) ? (offset + 2U) : pkt_len;
        }
        offset += 1U + (size_t)len;
    }
    return pkt_len;
}

bool dns_resolve_ipv4(const char *hostname, uint32_t *out_ipv4, uint64_t timeout_ms) {
    if (hostname == NULL || out_ipv4 == NULL || hostname[0] == '\0') {
        return false;
    }

    NetConfig cfg;
    ipv4_get_config(&cfg);
    if (cfg.dns_ip == 0U) {
        return false;
    }

    uint8_t query[DNS_MAX_PACKET];
    memzero(query, sizeof(query));
    DnsHeader *qhdr = (DnsHeader *)(void *)query;
    static uint16_t s_tx_id = 0x4400U;
    uint16_t tx_id = ++s_tx_id;

    qhdr->id_be = net_htons(tx_id);
    qhdr->flags_be = net_htons(0x0100U); /* Standard Query With Recursion Desired */
    qhdr->qdcount_be = net_htons(1U);

    size_t qname_len = 0U;
    if (!encode_dns_qname(hostname, query + sizeof(DnsHeader), sizeof(query) - sizeof(DnsHeader) - 4U, &qname_len)) {
        return false;
    }

    size_t pos = sizeof(DnsHeader) + qname_len;
    uint16_t qtype = net_htons(DNS_TYPE_A);
    uint16_t qclass = net_htons(DNS_CLASS_IN);
    memcpy(query + pos, &qtype, 2U);
    pos += 2U;
    memcpy(query + pos, &qclass, 2U);
    pos += 2U;

    uint16_t local_port = udp_allocate_ephemeral_port();
    if (!udp_bind(local_port)) {
        return false;
    }

    if (udp_send(local_port, cfg.dns_ip, cfg.dns_port, query, pos) != DRIVER_STATUS_OK) {
        udp_unbind(local_port);
        return false;
    }

    uint8_t resp[DNS_MAX_PACKET];
    int64_t got = udp_recv(local_port, resp, sizeof(resp), NULL, NULL, timeout_ms);
    udp_unbind(local_port);
    if (got < (int64_t)sizeof(DnsHeader)) {
        return false;
    }

    size_t resp_len = (size_t)got;
    const DnsHeader *rhdr = (const DnsHeader *)(const void *)resp;
    if (net_ntohs(rhdr->id_be) != tx_id) {
        return false;
    }
    uint16_t flags = net_ntohs(rhdr->flags_be);
    if ((flags & 0x8000U) == 0U || (flags & 0x000FU) != 0U) {
        return false;
    }

    uint16_t qdcount = net_ntohs(rhdr->qdcount_be);
    uint16_t ancount = net_ntohs(rhdr->ancount_be);
    size_t cursor = sizeof(DnsHeader);

    for (uint16_t q = 0U; q < qdcount && cursor < resp_len; q++) {
        cursor = skip_dns_name(resp, resp_len, cursor);
        cursor += 4U;
    }

    for (uint16_t a = 0U; a < ancount && cursor < resp_len; a++) {
        cursor = skip_dns_name(resp, resp_len, cursor);
        if ((cursor + 10U) > resp_len) {
            break;
        }
        uint16_t rtype = (uint16_t)(((uint16_t)resp[cursor] << 8U) | (uint16_t)resp[cursor + 1U]);
        uint16_t rclass = (uint16_t)(((uint16_t)resp[cursor + 2U] << 8U) | (uint16_t)resp[cursor + 3U]);
        uint16_t rdlen = (uint16_t)(((uint16_t)resp[cursor + 8U] << 8U) | (uint16_t)resp[cursor + 9U]);
        cursor += 10U;
        if ((cursor + rdlen) > resp_len) {
            break;
        }
        if (rtype == DNS_TYPE_A && rclass == DNS_CLASS_IN && rdlen == 4U) {
            uint32_t addr_be = 0U;
            memcpy(&addr_be, resp + cursor, 4U);
            *out_ipv4 = net_ntohl(addr_be);
            return true;
        }
        cursor += rdlen;
    }

    return false;
}
