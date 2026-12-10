#include "Socket.h"
#include "FreestandingRuntime.h"
#include "Tcp.h"
#include "Udp.h"

#include <stddef.h>

#define SOCKET_MAX_HANDLES 16U

typedef struct KernelSocket {
    bool in_use;
    uint32_t type;
    uint64_t owner_pid;
    uint16_t local_port;
    uint32_t remote_ip;
    uint16_t remote_port;
    bool has_remote;
    int tcp_conn_id;
} KernelSocket;

static KernelSocket g_sockets[SOCKET_MAX_HANDLES];

void socket_initialize(void) {
    memzero(g_sockets, sizeof(g_sockets));
    udp_initialize();
    tcp_initialize();
}

static KernelSocket *get_owned_socket(int64_t fd, uint64_t owner_pid) {
    if (fd < 0LL || fd >= (int64_t)SOCKET_MAX_HANDLES) {
        return NULL;
    }
    KernelSocket *sock = &g_sockets[fd];
    if (!sock->in_use || sock->owner_pid != owner_pid) {
        return NULL;
    }
    return sock;
}

int64_t socket_open(uint32_t socket_type, uint64_t owner_pid) {
    if (socket_type != SOCKET_TYPE_UDP && socket_type != SOCKET_TYPE_TCP) {
        return -1LL;
    }
    for (uint32_t i = 0U; i < SOCKET_MAX_HANDLES; i++) {
        if (!g_sockets[i].in_use) {
            memzero(&g_sockets[i], sizeof(g_sockets[i]));
            g_sockets[i].in_use = true;
            g_sockets[i].type = socket_type;
            g_sockets[i].owner_pid = owner_pid;
            g_sockets[i].tcp_conn_id = -1;
            if (socket_type == SOCKET_TYPE_UDP) {
                uint16_t port = udp_allocate_ephemeral_port();
                if (!udp_bind(port)) {
                    g_sockets[i].in_use = false;
                    return -5LL;
                }
                g_sockets[i].local_port = port;
            }
            return (int64_t)i;
        }
    }
    return -5LL;
}

int64_t socket_connect(int64_t fd, uint64_t owner_pid, uint32_t remote_ip, uint16_t remote_port) {
    KernelSocket *sock = get_owned_socket(fd, owner_pid);
    if (sock == NULL || remote_port == 0U) {
        return -1LL;
    }
    if (sock->type == SOCKET_TYPE_UDP) {
        sock->remote_ip = remote_ip;
        sock->remote_port = remote_port;
        sock->has_remote = true;
        return 0LL;
    }
    if (sock->tcp_conn_id >= 0) {
        tcp_close(sock->tcp_conn_id);
        sock->tcp_conn_id = -1;
    }
    int conn = tcp_connect(remote_ip, remote_port, 3000ULL);
    if (conn < 0) {
        return -5LL;
    }
    sock->tcp_conn_id = conn;
    sock->remote_ip = remote_ip;
    sock->remote_port = remote_port;
    sock->has_remote = true;
    return 0LL;
}

int64_t socket_send(int64_t fd,
                    uint64_t owner_pid,
                    const void *buf,
                    size_t len,
                    uint32_t dst_ip,
                    uint16_t dst_port) {
    KernelSocket *sock = get_owned_socket(fd, owner_pid);
    if (sock == NULL || (buf == NULL && len > 0U)) {
        return -1LL;
    }
    if (sock->type == SOCKET_TYPE_UDP) {
        uint32_t target_ip = (dst_port != 0U) ? dst_ip : sock->remote_ip;
        uint16_t target_port = (dst_port != 0U) ? dst_port : sock->remote_port;
        if (target_port == 0U) {
            return -1LL;
        }
        return (udp_send(sock->local_port, target_ip, target_port, buf, len) == DRIVER_STATUS_OK)
            ? (int64_t)len
            : -5LL;
    }
    if (sock->tcp_conn_id < 0) {
        return -1LL;
    }
    return tcp_send(sock->tcp_conn_id, buf, len);
}

int64_t socket_recv(int64_t fd,
                    uint64_t owner_pid,
                    void *buf,
                    size_t max_len,
                    uint32_t *out_src_ip,
                    uint16_t *out_src_port,
                    uint64_t timeout_ms) {
    KernelSocket *sock = get_owned_socket(fd, owner_pid);
    if (sock == NULL || buf == NULL) {
        return -1LL;
    }
    if (sock->type == SOCKET_TYPE_UDP) {
        return udp_recv(sock->local_port, buf, max_len, out_src_ip, out_src_port, timeout_ms);
    }
    if (sock->tcp_conn_id < 0) {
        return -1LL;
    }
    if (out_src_ip != NULL) {
        *out_src_ip = sock->remote_ip;
    }
    if (out_src_port != NULL) {
        *out_src_port = sock->remote_port;
    }
    return tcp_recv(sock->tcp_conn_id, buf, max_len, timeout_ms);
}

int64_t socket_close(int64_t fd, uint64_t owner_pid) {
    KernelSocket *sock = get_owned_socket(fd, owner_pid);
    if (sock == NULL) {
        return -1LL;
    }
    if (sock->type == SOCKET_TYPE_UDP && sock->local_port != 0U) {
        udp_unbind(sock->local_port);
    } else if (sock->type == SOCKET_TYPE_TCP && sock->tcp_conn_id >= 0) {
        tcp_close(sock->tcp_conn_id);
    }
    memzero(sock, sizeof(*sock));
    return 0LL;
}

void socket_release_by_pid(uint64_t owner_pid) {
    for (uint32_t i = 0U; i < SOCKET_MAX_HANDLES; i++) {
        if (g_sockets[i].in_use && g_sockets[i].owner_pid == owner_pid) {
            (void)socket_close((int64_t)i, owner_pid);
        }
    }
}
