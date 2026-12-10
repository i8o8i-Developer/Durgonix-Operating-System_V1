#ifndef DOS_KERNEL_IPV4_H
#define DOS_KERNEL_IPV4_H

#include "DeviceDriver.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IP_PROTO_ICMP 1U
#define IP_PROTO_TCP  6U
#define IP_PROTO_UDP  17U

typedef struct NetConfig {
    uint32_t local_ip;
    uint32_t subnet_mask;
    uint32_t gateway_ip;
    uint32_t dns_ip;
    uint16_t dns_port;
} NetConfig;

void ipv4_initialize(void);
void ipv4_get_config(NetConfig *out_cfg);
void ipv4_set_dns_server(uint32_t dns_ip, uint16_t dns_port);
DriverStatus ipv4_send_packet(uint32_t dst_ip, uint8_t protocol, const void *payload, size_t payload_len);
void ipv4_handle_packet(const uint8_t *payload, size_t len);
bool ipv4_ping(uint32_t target_ip, uint64_t timeout_ms, uint32_t *out_rtt_ms);

#endif
