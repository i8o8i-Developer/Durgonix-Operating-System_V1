#include "NetworkTest.h"
#include "Arp.h"
#include "Ipv4.h"
#include "NetByteOrder.h"
#include "NetDevice.h"
#include "Panic.h"
#include "RtcClock.h"
#include "Serial.h"
#include "Socket.h"

#include <stddef.h>

static void serial_write_ipv4(uint32_t ip) {
    serial_write_dec_u64((ip >> 24U) & 0xFFU);
    serial_write_char('.');
    serial_write_dec_u64((ip >> 16U) & 0xFFU);
    serial_write_char('.');
    serial_write_dec_u64((ip >> 8U) & 0xFFU);
    serial_write_char('.');
    serial_write_dec_u64(ip & 0xFFU);
}

void network_run_self_tests(void) {
    RtcDateTime now;
    if (rtc_read_datetime(&now) != DRIVER_STATUS_OK) {
        KERNEL_PANIC("CMOS RTC Clock Read Failed During Hardware Verification");
    }
    serial_write_string("[DOS RTC] Current UTC Date/Time: ");
    serial_write_dec_u64(now.year);
    serial_write_char('-');
    serial_write_dec_u64(now.month);
    serial_write_char('-');
    serial_write_dec_u64(now.day);
    serial_write_char(' ');
    serial_write_dec_u64(now.hour);
    serial_write_char(':');
    serial_write_dec_u64(now.minute);
    serial_write_char(':');
    serial_write_dec_u64(now.second);
    serial_write_line("");

    ipv4_initialize();
    socket_initialize();

    NetDevice *nic = net_device_get_primary();
    if (nic == NULL) {
        KERNEL_PANIC("Primary Network Device Missing");
    }

    if (net_htons(0x1234U) != 0x3412U || net_htonl(0x11223344U) != 0x44332211U) {
        KERNEL_PANIC("Network Byte-Order Conversion Self-Test Failed");
    }

    /* Verify Socket Error Diagnostics Reject Invalid Types And Unowned Handles. */
    if (socket_open(99U, 0ULL) >= 0LL ||
        socket_send(-1LL, 0ULL, "x", 1U, 0U, 0U) >= 0LL ||
        socket_close(0LL, 999ULL) >= 0LL) {
        KERNEL_PANIC("Socket Layer Failed Invalid Argument Rejection");
    }

    if (!nic->link_up) {
        serial_write_line("[DOS NET TEST] WARN: NIC Link Down At Boot (Continuing Without Live Gateway Ping)");
        return;
    }

    NetConfig cfg;
    ipv4_get_config(&cfg);
    uint32_t rtt_ms = 0U;
    if (!ipv4_ping(cfg.gateway_ip, 2500ULL, &rtt_ms)) {
        serial_write_line("[DOS NET TEST] WARN: Gateway ICMP Ping Timed Out (Continuing Desktop Boot)");
        return;
    }

    serial_write_string("[DOS NET] Gateway Ping OK Target=");
    serial_write_ipv4(cfg.gateway_ip);
    serial_write_string(" RTT=");
    serial_write_dec_u64(rtt_ms);
    serial_write_line(" ms");

    serial_write_line("[DOS NET TEST] PASS: Verified E1000/E1000E, ARP, IPv4/ICMP, RTC, And Socket Diagnostics");
}
