#include "Ethernet.h"
#include "Arp.h"
#include "CpuControl.h"
#include "FreestandingRuntime.h"
#include "Ipv4.h"
#include "NetByteOrder.h"

#include <stddef.h>

DriverStatus ethernet_send_frame(const uint8_t dst_mac[NET_MAC_ADDR_LEN],
                                 uint16_t ethertype,
                                 const void *payload,
                                 size_t payload_len) {
    NetDevice *dev = net_device_get_primary();
    if (dev == NULL || dst_mac == NULL || payload == NULL) {
        return DRIVER_STATUS_INVALID_ARG;
    }
    if ((sizeof(EthernetHeader) + payload_len) > NET_MAX_FRAME_SIZE) {
        return DRIVER_STATUS_INVALID_ARG;
    }

    uint8_t frame[NET_MAX_FRAME_SIZE];
    EthernetHeader *hdr = (EthernetHeader *)(void *)frame;
    memcpy(hdr->dst_mac, dst_mac, NET_MAC_ADDR_LEN);
    memcpy(hdr->src_mac, dev->mac_addr, NET_MAC_ADDR_LEN);
    hdr->ethertype_be = net_htons(ethertype);
    memcpy(frame + sizeof(EthernetHeader), payload, payload_len);

    return net_device_transmit(dev, frame, sizeof(EthernetHeader) + payload_len);
}

void ethernet_poll(void) {
    NetDevice *dev = net_device_get_primary();
    if (dev == NULL) {
        return;
    }

    uint8_t frame[NET_MAX_FRAME_SIZE];
    for (uint32_t budget = 0U; budget < 16U; budget++) {
        size_t len = 0U;
        if (!net_device_poll_receive(dev, frame, sizeof(frame), &len)) {
            break;
        }
        if (len < sizeof(EthernetHeader)) {
            continue;
        }

        const EthernetHeader *hdr = (const EthernetHeader *)(const void *)frame;
        uint16_t ethertype = net_ntohs(hdr->ethertype_be);
        const uint8_t *payload = frame + sizeof(EthernetHeader);
        size_t payload_len = len - sizeof(EthernetHeader);

        if (ethertype == ETH_TYPE_ARP) {
            arp_handle_packet(payload, payload_len);
        } else if (ethertype == ETH_TYPE_IPV4) {
            ipv4_handle_packet(payload, payload_len);
        }
    }
}

void net_delay_or_poll_step(void) {
    uint64_t saved = cpu_save_and_disable_interrupts();
    cpu_enable_interrupts();
    cpu_halt_once();
    cpu_restore_interrupts(saved);
}
