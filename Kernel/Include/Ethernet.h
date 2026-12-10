#ifndef DOS_KERNEL_ETHERNET_H
#define DOS_KERNEL_ETHERNET_H

#include "DeviceDriver.h"
#include "NetDevice.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ETH_TYPE_IPV4 0x0800U
#define ETH_TYPE_ARP  0x0806U

typedef struct __attribute__((packed)) EthernetHeader {
    uint8_t dst_mac[NET_MAC_ADDR_LEN];
    uint8_t src_mac[NET_MAC_ADDR_LEN];
    uint16_t ethertype_be;
} EthernetHeader;

DriverStatus ethernet_send_frame(const uint8_t dst_mac[NET_MAC_ADDR_LEN],
                                 uint16_t ethertype,
                                 const void *payload,
                                 size_t payload_len);
void ethernet_poll(void);
void net_delay_or_poll_step(void);

#endif
