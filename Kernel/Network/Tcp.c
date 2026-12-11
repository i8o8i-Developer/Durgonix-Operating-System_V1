#include "Tcp.h"
#include "Ethernet.h"
#include "FreestandingRuntime.h"
#include "Ipv4.h"
#include "NetByteOrder.h"
#include "Timer.h"

#include <stddef.h>

#define TCP_MAX_CONNS       8U
#define TCP_RX_BUF_CAP      2048U
#define TCP_MAX_SEGMENT     1024U

#define TCP_FLAG_FIN        0x01U
#define TCP_FLAG_SYN        0x02U
#define TCP_FLAG_RST        0x04U
#define TCP_FLAG_PSH        0x08U
#define TCP_FLAG_ACK        0x10U

typedef enum TcpState {
    TCP_STATE_CLOSED = 0,
    TCP_STATE_SYN_SENT = 1,
    TCP_STATE_ESTABLISHED = 2,
    TCP_STATE_FIN_WAIT = 3,
    TCP_STATE_PEER_CLOSED = 4
} TcpState;

typedef struct __attribute__((packed)) TcpHeader {
    uint16_t src_port_be;
    uint16_t dst_port_be;
    uint32_t seq_be;
    uint32_t ack_be;
    uint8_t data_offset;
    uint8_t flags;
    uint16_t window_be;
    uint16_t checksum_be;
    uint16_t urgent_be;
} TcpHeader;

typedef struct TcpConnection {
    bool in_use;
    TcpState state;
    uint32_t remote_ip;
    uint16_t local_port;
    uint16_t remote_port;
    uint32_t snd_nxt;
    uint32_t snd_una;
    uint32_t rcv_nxt;
    uint8_t rx_buf[TCP_RX_BUF_CAP];
    size_t rx_len;
} TcpConnection;

static TcpConnection g_tcp_conns[TCP_MAX_CONNS];
static uint16_t g_tcp_next_port = 52000U;

static bool tcp_seq_lt(uint32_t a, uint32_t b) {
    return (int32_t)(a - b) < 0;
}

static bool tcp_seq_gt(uint32_t a, uint32_t b) {
    return (int32_t)(a - b) > 0;
}

static bool tcp_seq_ge(uint32_t a, uint32_t b) {
    return (int32_t)(a - b) >= 0;
}

static uint16_t tcp_allocate_local_port(void) {
    for (uint32_t attempt = 0U; attempt < 13536U; attempt++) {
        uint16_t candidate = g_tcp_next_port++;
        if (g_tcp_next_port < 52000U) {
            g_tcp_next_port = 52000U;
        }
        bool busy = false;
        for (uint32_t i = 0U; i < TCP_MAX_CONNS; i++) {
            if (g_tcp_conns[i].in_use && g_tcp_conns[i].local_port == candidate) {
                busy = true;
                break;
            }
        }
        if (!busy) {
            return candidate;
        }
    }
    return 52000U;
}

void tcp_initialize(void) {
    memzero(g_tcp_conns, sizeof(g_tcp_conns));
    g_tcp_next_port = 52000U;
}

static uint16_t compute_tcp_checksum(uint32_t src_ip,
                                     uint32_t dst_ip,
                                     const uint8_t *tcp_seg,
                                     size_t tcp_len) {
    uint32_t sum = 0U;
    uint32_t src_be = net_htonl(src_ip);
    uint32_t dst_be = net_htonl(dst_ip);
    uint16_t proto_len[2];
    proto_len[0] = net_htons((uint16_t)IP_PROTO_TCP);
    proto_len[1] = net_htons((uint16_t)tcp_len);

    sum = net_checksum_accumulate(sum, &src_be, sizeof(src_be));
    sum = net_checksum_accumulate(sum, &dst_be, sizeof(dst_be));
    sum = net_checksum_accumulate(sum, proto_len, sizeof(proto_len));
    sum = net_checksum_accumulate(sum, tcp_seg, tcp_len);
    return net_checksum_finalize(sum);
}

static DriverStatus send_tcp_segment(const TcpConnection *conn,
                                     uint8_t flags,
                                     const void *payload,
                                     size_t payload_len) {
    if (payload_len > TCP_MAX_SEGMENT) {
        return DRIVER_STATUS_INVALID_ARG;
    }

    uint8_t seg[sizeof(TcpHeader) + TCP_MAX_SEGMENT];
    size_t total_len = sizeof(TcpHeader) + payload_len;
    TcpHeader *hdr = (TcpHeader *)(void *)seg;
    memzero(hdr, sizeof(*hdr));
    hdr->src_port_be = net_htons(conn->local_port);
    hdr->dst_port_be = net_htons(conn->remote_port);
    hdr->seq_be = net_htonl(conn->snd_nxt);
    hdr->ack_be = net_htonl(conn->rcv_nxt);
    hdr->data_offset = (uint8_t)(5U << 4U);
    hdr->flags = flags;
    size_t window_avail = (conn->rx_len < TCP_RX_BUF_CAP) ? (TCP_RX_BUF_CAP - conn->rx_len) : 0U;
    hdr->window_be = net_htons((uint16_t)window_avail);

    if (payload_len > 0U && payload != NULL) {
        memcpy(seg + sizeof(TcpHeader), payload, payload_len);
    }

    NetConfig cfg;
    ipv4_get_config(&cfg);
    hdr->checksum_be = net_htons(compute_tcp_checksum(cfg.local_ip, conn->remote_ip, seg, total_len));

    return ipv4_send_packet(conn->remote_ip, IP_PROTO_TCP, seg, total_len);
}

void tcp_handle_packet(uint32_t src_ip, uint32_t dst_ip, const uint8_t *payload, size_t len) {
    (void)dst_ip;
    if (payload == NULL || len < sizeof(TcpHeader)) {
        return;
    }

    const TcpHeader *hdr = (const TcpHeader *)(const void *)payload;
    uint8_t hdr_len = (uint8_t)((hdr->data_offset >> 4U) * 4U);
    if (hdr_len < sizeof(TcpHeader) || (size_t)hdr_len > len) {
        return;
    }

    uint16_t src_port = net_ntohs(hdr->src_port_be);
    uint16_t dst_port = net_ntohs(hdr->dst_port_be);
    uint32_t seq = net_ntohl(hdr->seq_be);
    uint32_t ack = net_ntohl(hdr->ack_be);

    TcpConnection *conn = NULL;
    for (uint32_t i = 0U; i < TCP_MAX_CONNS; i++) {
        if (g_tcp_conns[i].in_use &&
            g_tcp_conns[i].remote_ip == src_ip &&
            g_tcp_conns[i].remote_port == src_port &&
            g_tcp_conns[i].local_port == dst_port) {
            conn = &g_tcp_conns[i];
            break;
        }
    }
    if (conn == NULL) {
        return;
    }

    if ((hdr->flags & TCP_FLAG_RST) != 0U) {
        if (seq == conn->rcv_nxt || conn->state == TCP_STATE_SYN_SENT) {
            conn->state = TCP_STATE_PEER_CLOSED;
        }
        return;
    }

    if ((hdr->flags & TCP_FLAG_ACK) != 0U &&
        tcp_seq_gt(ack, conn->snd_una) &&
        !tcp_seq_gt(ack, conn->snd_nxt)) {
        conn->snd_una = ack;
    }

    if (conn->state == TCP_STATE_SYN_SENT &&
        (hdr->flags & (TCP_FLAG_SYN | TCP_FLAG_ACK)) == (TCP_FLAG_SYN | TCP_FLAG_ACK)) {
        conn->rcv_nxt = seq + 1U;
        conn->state = TCP_STATE_ESTABLISHED;
        (void)send_tcp_segment(conn, TCP_FLAG_ACK, NULL, 0U);
        return;
    }

    const uint8_t *data = payload + hdr_len;
    size_t data_len = len - (size_t)hdr_len;
    bool need_ack = false;

    if (data_len > 0U && seq == conn->rcv_nxt) {
        size_t avail = TCP_RX_BUF_CAP - conn->rx_len;
        size_t copy_len = (data_len < avail) ? data_len : avail;
        if (copy_len > 0U) {
            memcpy(conn->rx_buf + conn->rx_len, data, copy_len);
            conn->rx_len += copy_len;
            conn->rcv_nxt += (uint32_t)copy_len;
            need_ack = true;
        }
    }

    if ((hdr->flags & TCP_FLAG_FIN) != 0U) {
        conn->rcv_nxt += 1U;
        if (conn->state == TCP_STATE_ESTABLISHED) {
            conn->state = TCP_STATE_PEER_CLOSED;
        } else {
            conn->state = TCP_STATE_CLOSED;
        }
        need_ack = true;
    }

    if (need_ack) {
        (void)send_tcp_segment(conn, TCP_FLAG_ACK, NULL, 0U);
    }
}

int tcp_connect(uint32_t remote_ip, uint16_t remote_port, uint64_t timeout_ms) {
    if (remote_port == 0U) {
        return -1;
    }

    int slot = -1;
    for (uint32_t i = 0U; i < TCP_MAX_CONNS; i++) {
        if (!g_tcp_conns[i].in_use) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        return -1;
    }

    TcpConnection *conn = &g_tcp_conns[slot];
    memzero(conn, sizeof(*conn));
    conn->in_use = true;
    conn->state = TCP_STATE_SYN_SENT;
    conn->remote_ip = remote_ip;
    conn->remote_port = remote_port;
    conn->local_port = tcp_allocate_local_port();
    conn->snd_nxt = 0x10000000U + ((uint32_t)timer_get_ticks() * 1024U);
    conn->snd_una = conn->snd_nxt;

    uint64_t start_ms = timer_get_uptime_ms();
    if (send_tcp_segment(conn, TCP_FLAG_SYN, NULL, 0U) != DRIVER_STATUS_OK) {
        memzero(conn, sizeof(*conn));
        return -1;
    }
    conn->snd_nxt += 1U;

    for (;;) {
        ethernet_poll();
        if (conn->state == TCP_STATE_ESTABLISHED) {
            return slot;
        }
        if (conn->state == TCP_STATE_PEER_CLOSED ||
            (timer_get_uptime_ms() - start_ms) >= timeout_ms) {
            memzero(conn, sizeof(*conn));
            return -1;
        }
        net_delay_or_poll_step();
    }
}

int64_t tcp_send(int conn_id, const void *data, size_t len) {
    if (conn_id < 0 || conn_id >= (int)TCP_MAX_CONNS || !g_tcp_conns[conn_id].in_use) {
        return -1LL;
    }
    TcpConnection *conn = &g_tcp_conns[conn_id];
    if (conn->state != TCP_STATE_ESTABLISHED || (data == NULL && len > 0U)) {
        return -1LL;
    }
    if (len == 0U) {
        return 0LL;
    }

    size_t chunk = (len > TCP_MAX_SEGMENT) ? TCP_MAX_SEGMENT : len;
    uint32_t expected_ack = conn->snd_nxt + (uint32_t)chunk;
    if (send_tcp_segment(conn, (uint8_t)(TCP_FLAG_PSH | TCP_FLAG_ACK), data, chunk) != DRIVER_STATUS_OK) {
        return -1LL;
    }
    conn->snd_nxt = expected_ack;

    uint64_t start_ms = timer_get_uptime_ms();
    while (tcp_seq_lt(conn->snd_una, expected_ack)) {
        ethernet_poll();
        if (tcp_seq_ge(conn->snd_una, expected_ack)) {
            break;
        }
        if (conn->state == TCP_STATE_PEER_CLOSED ||
            (timer_get_uptime_ms() - start_ms) >= 2000ULL) {
            conn->snd_nxt = conn->snd_una;
            return -5LL;
        }
        net_delay_or_poll_step();
    }

    return (int64_t)chunk;
}

int64_t tcp_recv(int conn_id, void *out_buf, size_t max_len, uint64_t timeout_ms) {
    if (conn_id < 0 || conn_id >= (int)TCP_MAX_CONNS || !g_tcp_conns[conn_id].in_use || out_buf == NULL) {
        return -1LL;
    }
    TcpConnection *conn = &g_tcp_conns[conn_id];
    if (max_len == 0U) {
        return 0LL;
    }

    uint64_t start_ms = timer_get_uptime_ms();
    for (;;) {
        ethernet_poll();
        if (conn->rx_len > 0U) {
            size_t copy_len = (conn->rx_len < max_len) ? conn->rx_len : max_len;
            memcpy(out_buf, conn->rx_buf, copy_len);
            if (copy_len < conn->rx_len) {
                memmove(conn->rx_buf, conn->rx_buf + copy_len, conn->rx_len - copy_len);
            }
            conn->rx_len -= copy_len;
            return (int64_t)copy_len;
        }
        if (conn->state == TCP_STATE_PEER_CLOSED || conn->state == TCP_STATE_CLOSED) {
            return 0LL;
        }
        if ((timer_get_uptime_ms() - start_ms) >= timeout_ms) {
            return -5LL;
        }
        net_delay_or_poll_step();
    }
}

void tcp_close(int conn_id) {
    if (conn_id < 0 || conn_id >= (int)TCP_MAX_CONNS || !g_tcp_conns[conn_id].in_use) {
        return;
    }
    TcpConnection *conn = &g_tcp_conns[conn_id];
    if (conn->state == TCP_STATE_ESTABLISHED || conn->state == TCP_STATE_PEER_CLOSED) {
        conn->state = TCP_STATE_FIN_WAIT;
        (void)send_tcp_segment(conn, (uint8_t)(TCP_FLAG_FIN | TCP_FLAG_ACK), NULL, 0U);
        conn->snd_nxt += 1U;

        uint64_t start_ms = timer_get_uptime_ms();
        while ((timer_get_uptime_ms() - start_ms) < 100ULL && conn->state != TCP_STATE_CLOSED) {
            ethernet_poll();
            net_delay_or_poll_step();
        }
    }
    memzero(conn, sizeof(*conn));
}
