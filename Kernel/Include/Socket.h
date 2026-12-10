#ifndef DOS_KERNEL_SOCKET_H
#define DOS_KERNEL_SOCKET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SOCKET_TYPE_UDP 1U
#define SOCKET_TYPE_TCP 2U

void socket_initialize(void);
int64_t socket_open(uint32_t socket_type, uint64_t owner_pid);
int64_t socket_connect(int64_t fd, uint64_t owner_pid, uint32_t remote_ip, uint16_t remote_port);
int64_t socket_send(int64_t fd,
                    uint64_t owner_pid,
                    const void *buf,
                    size_t len,
                    uint32_t dst_ip,
                    uint16_t dst_port);
int64_t socket_recv(int64_t fd,
                    uint64_t owner_pid,
                    void *buf,
                    size_t max_len,
                    uint32_t *out_src_ip,
                    uint16_t *out_src_port,
                    uint64_t timeout_ms);
int64_t socket_close(int64_t fd, uint64_t owner_pid);
void socket_release_by_pid(uint64_t owner_pid);

#endif
