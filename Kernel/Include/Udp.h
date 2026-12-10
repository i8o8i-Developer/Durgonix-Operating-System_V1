#ifndef DOS_KERNEL_UDP_H
#define DOS_KERNEL_UDP_H

#include "DeviceDriver.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UDP_MAX_PAYLOAD_BYTES 1024U

void udp_initialize(void);
uint16_t udp_allocate_ephemeral_port(void);
bool udp_bind(uint16_t local_port);
void udp_unbind(uint16_t local_port);
DriverStatus udp_send(uint16_t src_port,
                      uint32_t dst_ip,
                      uint16_t dst_port,
                      const void *payload,
                      size_t payload_len);
int64_t udp_recv(uint16_t local_port,
                 void *out_buf,
                 size_t max_len,
                 uint32_t *out_src_ip,
                 uint16_t *out_src_port,
                 uint64_t timeout_ms);
void udp_handle_packet(uint32_t src_ip, uint32_t dst_ip, const uint8_t *payload, size_t len);

#endif
