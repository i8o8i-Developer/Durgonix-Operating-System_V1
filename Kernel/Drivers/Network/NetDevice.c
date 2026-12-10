#include "NetDevice.h"

#include <stddef.h>

static NetDevice *g_primary_net_device = NULL;

void net_device_registry_init(void) {
    g_primary_net_device = NULL;
}

bool net_device_register(NetDevice *device) {
    if (device == NULL || device->transmit == NULL || device->poll_receive == NULL) {
        return false;
    }
    if (g_primary_net_device == NULL) {
        g_primary_net_device = device;
    }
    return true;
}

NetDevice *net_device_get_primary(void) {
    return g_primary_net_device;
}

DriverStatus net_device_transmit(NetDevice *dev, const uint8_t *frame, size_t length) {
    if (dev == NULL || frame == NULL || length == 0U || length > NET_MAX_FRAME_SIZE || dev->transmit == NULL) {
        return DRIVER_STATUS_INVALID_ARG;
    }
    if (!dev->link_up) {
        dev->tx_errors++;
        return DRIVER_STATUS_IO_ERROR;
    }
    DriverStatus status = dev->transmit(dev, frame, length);
    if (status == DRIVER_STATUS_OK) {
        dev->tx_packets++;
    } else {
        dev->tx_errors++;
    }
    return status;
}

bool net_device_poll_receive(NetDevice *dev, uint8_t *out_frame, size_t max_len, size_t *out_len) {
    if (dev == NULL || out_frame == NULL || max_len == 0U || out_len == NULL || dev->poll_receive == NULL) {
        return false;
    }
    bool got = dev->poll_receive(dev, out_frame, max_len, out_len);
    if (got) {
        dev->rx_packets++;
    }
    return got;
}
