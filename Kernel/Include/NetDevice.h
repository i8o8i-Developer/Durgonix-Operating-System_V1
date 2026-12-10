#ifndef DOS_KERNEL_NET_DEVICE_H
#define DOS_KERNEL_NET_DEVICE_H

#include "DeviceDriver.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NET_MAC_ADDR_LEN   6U
#define NET_MTU_DEFAULT    1500U
#define NET_MAX_FRAME_SIZE 1518U

typedef struct NetDevice NetDevice;

struct NetDevice {
    const char *name;
    uint8_t mac_addr[NET_MAC_ADDR_LEN];
    uint16_t mtu;
    bool link_up;
    void *driver_ctx;
    uint64_t tx_packets;
    uint64_t rx_packets;
    uint64_t tx_errors;
    uint64_t rx_errors;
    DriverStatus (*transmit)(NetDevice *dev, const uint8_t *frame, size_t length);
    bool (*poll_receive)(NetDevice *dev, uint8_t *out_frame, size_t max_len, size_t *out_len);
};

void net_device_registry_init(void);
bool net_device_register(NetDevice *device);
NetDevice *net_device_get_primary(void);
DriverStatus net_device_transmit(NetDevice *dev, const uint8_t *frame, size_t length);
bool net_device_poll_receive(NetDevice *dev, uint8_t *out_frame, size_t max_len, size_t *out_len);

#endif
