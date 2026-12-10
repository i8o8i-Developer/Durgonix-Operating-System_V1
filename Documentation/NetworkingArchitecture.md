# DOS V1 Networking Architecture (Milestone 11)

## Layered Protocol Design

```text
+-------------------------------------------------------------------+
|      User Space: NetTest.elf / Shell.elf (DosUserRuntime.h)       |
+-------------------------------------------------------------------+
                 |  SYSCALL ABI v1 (SYS_NET_*)
                 v
+-------------------------------------------------------------------+
|  Socket & Application Layer (Socket.c + Dns.c Over UDP Port 53)   |
+-------------------------------------------------------------------+
|  Transport Layer: Udp.c (Datagrams) -> Tcp.c (Stream State Machine)|
+-------------------------------------------------------------------+
|  Network Layer: Ipv4.c (Checksums, ICMP Echo) + Arp.c (MAC Cache) |
+-------------------------------------------------------------------+
|  Data Link & Driver Layer: NetDevice.c -> E1000Net.c (BAR0 MMIO)  |
+-------------------------------------------------------------------+
```

## Network Device Interface (`NetDevice`)

Defined In [NetDevice.h](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Include/NetDevice.h):

- Separates Protocol Layers From Physical NIC Hardware.
- Tracks Device Name, `6`-Byte MAC Address, MTU (`1500`), Link State, And TX/RX Error Counters.
- Exposes `transmit()` And `poll_receive()` Callbacks For Controlled Polling And Interrupt-Cooperating I/O.

## Intel `e1000` / `e1000e` NIC Driver (`E1000Net.c`)

- Probes PCI Class `0x02:0x00` Matching Vendor `0x8086` And Device `0x100E` (`82540EM`) Or `0x10D3` (`82574L` Default `q35` NIC).
- Maps `128 KiB` `BAR0` MMIO Region With `VMM_FLAG_NO_CACHE`, Enables PCI Bus Mastering + Memory Space, Reads Hardware MAC From `RAL0`/`RAH0` (Or Card-Specific `EERD` Fallback), Initializes `16` RX Descriptors + `8` TX Descriptors In Allocatable `4 KiB` Physical Frames, And Polls Descriptor `DD` Completion Bits.

## IP Configuration (Controlled QEMU SLIRP Default)

| Parameter | Default Value |
|---|---|
| Guest IPv4 Address | `10.0.2.15` |
| Subnet Mask | `255.255.255.0` |
| Default Gateway | `10.0.2.2` |
| Default DNS Server | `10.0.2.3:53` (Overridable For Offline Controlled Testing) |

## User-Space Networking Syscalls (`ABI Version 1`)

| Number | Name | Purpose |
|---|---|---|
| `10` | `SYS_NET_INFO` | Query Link Status, MAC, IPv4, Gateway, DNS, And Packet Counters |
| `11` | `SYS_NET_SOCKET` | Allocate `SOCK_DGRAM` (UDP) Or `SOCK_STREAM` (TCP) Socket Handle |
| `12` | `SYS_NET_CONNECT` | Set Peer Endpoint Or Execute TCP 3-Way Handshake |
| `13` | `SYS_NET_SEND` | Transmit Validated User Buffer Over UDP Or Connected TCP Socket |
| `14` | `SYS_NET_RECV` | Receive Datagram Or TCP Payload Into Validated User Buffer With Timeout |
| `15` | `SYS_NET_CLOSE` | Send TCP FIN (If Connected) And Release Socket Slot |
| `16` | `SYS_NET_RESOLVE` | Resolve Hostname To IPv4 Using DNS-Over-UDP (`A` Record) |
| `17` | `SYS_NET_PING` | Perform ARP + ICMP Echo Request/Reply Against Target IPv4 |
