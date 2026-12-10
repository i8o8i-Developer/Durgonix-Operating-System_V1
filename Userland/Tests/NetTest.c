#include "DosUserRuntime.h"

#define TEST_HOST_UDP_PORT 18080U
#define TEST_HOST_TCP_PORT 18081U
#define TEST_HOST_DNS_PORT 18053U

int64_t user_main(void) {
    DosNetInfo info;
    user_memzero(&info, sizeof(info));
    if (dos_net_info(&info) != SYSCALL_OK || info.link_up == 0U) {
        user_println("[USER NET TEST] FAIL: Link Down Or Network Info Unavailable");
        return 10;
    }

    /* 1. Verify User Pointer Validation Rejects Kernel Address On Socket Send. */
    int64_t bad_udp = dos_net_socket(DOS_SOCK_DGRAM);
    if (bad_udp < 0LL) {
        return 11;
    }
    DosNetEndpoint gw_udp = {DOS_IPV4(10U, 0U, 2U, 2U), TEST_HOST_UDP_PORT, 0U};
    if (dos_net_send(bad_udp, (const void *)0xFFFFFFFF80000000ULL, 16U, &gw_udp) >= 0LL) {
        (void)dos_net_close(bad_udp);
        return 12;
    }
    (void)dos_net_close(bad_udp);

    /* 2. Verify Ring 3 ICMP Ping Against QEMU Gateway (10.0.2.2). */
    uint32_t rtt_ms = 0U;
    if (dos_net_ping(DOS_IPV4(10U, 0U, 2U, 2U), &rtt_ms) != SYSCALL_OK) {
        user_println("[USER NET TEST] FAIL: ICMP Ping To 10.0.2.2 Failed");
        return 13;
    }

    /* 3. Verify UDP Socket Packet Exchange With Controlled QEMU Peer. */
    int64_t udp_fd = dos_net_socket(DOS_SOCK_DGRAM);
    if (udp_fd < 0LL || dos_net_connect(udp_fd, &gw_udp) != SYSCALL_OK) {
        user_println("[USER NET TEST] FAIL: UDP Socket Open/Connect Failed");
        return 14;
    }
    const char *udp_msg = "DOS-UDP-PING";
    if (dos_net_send(udp_fd, udp_msg, user_strlen(udp_msg), NULL) != (int64_t)user_strlen(udp_msg)) {
        (void)dos_net_close(udp_fd);
        user_println("[USER NET TEST] FAIL: UDP Send Failed");
        return 15;
    }
    char rx_buf[128];
    user_memzero(rx_buf, sizeof(rx_buf));
    int64_t udp_got = dos_net_recv(udp_fd, rx_buf, sizeof(rx_buf) - 1U, NULL);
    (void)dos_net_close(udp_fd);
    if (udp_got <= 0LL || user_strcmp(rx_buf, "ECHO:DOS-UDP-PING") != 0) {
        user_println("[USER NET TEST] FAIL: Unexpected UDP Echo Reply");
        return 16;
    }

    /* 4. Verify TCP Stream Connection & Exchange With Controlled QEMU Peer. */
    int64_t tcp_fd = dos_net_socket(DOS_SOCK_STREAM);
    DosNetEndpoint gw_tcp = {DOS_IPV4(10U, 0U, 2U, 2U), TEST_HOST_TCP_PORT, 0U};
    if (tcp_fd < 0LL || dos_net_connect(tcp_fd, &gw_tcp) != SYSCALL_OK) {
        user_println("[USER NET TEST] FAIL: TCP Handshake Failed");
        return 17;
    }
    const char *tcp_msg = "DOS-TCP-PING";
    if (dos_net_send(tcp_fd, tcp_msg, user_strlen(tcp_msg), NULL) != (int64_t)user_strlen(tcp_msg)) {
        (void)dos_net_close(tcp_fd);
        user_println("[USER NET TEST] FAIL: TCP Send Failed");
        return 18;
    }
    user_memzero(rx_buf, sizeof(rx_buf));
    int64_t tcp_got = dos_net_recv(tcp_fd, rx_buf, sizeof(rx_buf) - 1U, NULL);
    (void)dos_net_close(tcp_fd);
    if (tcp_got <= 0LL || user_strcmp(rx_buf, "ECHO:DOS-TCP-PING") != 0) {
        user_println("[USER NET TEST] FAIL: Unexpected TCP Echo Reply");
        return 19;
    }

    /* 5. Verify DNS A-Record Resolution Over UDP Against Controlled Local DNS Server. */
    (void)dos_net_set_dns(DOS_IPV4(10U, 0U, 2U, 2U), TEST_HOST_DNS_PORT);
    uint32_t resolved_ip = 0U;
    if (dos_net_resolve("durgonix.dos", &resolved_ip) != SYSCALL_OK ||
        resolved_ip != DOS_IPV4(10U, 0U, 2U, 42U)) {
        user_println("[USER NET TEST] FAIL: DNS Resolution Failed");
        return 20;
    }

    user_println("[USER NET TEST] PASS: Verified Ring 3 ICMP, UDP, TCP, And DNS Packet Exchange");
    return 0;
}
