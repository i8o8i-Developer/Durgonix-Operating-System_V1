#ifndef DOS_KERNEL_ARP_H
#define DOS_KERNEL_ARP_H

#include "NetDevice.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void arp_initialize(void);
void arp_handle_packet(const uint8_t *payload, size_t len);
bool arp_resolve(uint32_t target_ip, uint8_t out_mac[NET_MAC_ADDR_LEN], uint64_t timeout_ms);

#endif
