#ifndef DOS_KERNEL_TCP_H
#define DOS_KERNEL_TCP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void tcp_initialize(void);
int tcp_connect(uint32_t remote_ip, uint16_t remote_port, uint64_t timeout_ms);
int64_t tcp_send(int conn_id, const void *data, size_t len);
int64_t tcp_recv(int conn_id, void *out_buf, size_t max_len, uint64_t timeout_ms);
void tcp_close(int conn_id);
void tcp_handle_packet(uint32_t src_ip, uint32_t dst_ip, const uint8_t *payload, size_t len);

#endif
