# ADR 0011: Intel `e1000`/`e1000e` NIC, Layered IPv4/UDP/TCP/DNS Stack, And Hardware Matrix

- **Status:** Accepted
- **Milestone:** Milestone 11 — Networking And Advanced Drivers

## Context

Milestone 11 Requires Network Device Interfaces, A Supported QEMU Network Driver, Ethernet/IP Foundations, UDP Implemented Before TCP, DNS And Socket Abstractions, Additional Hardware Drivers Grounded In A Documented Hardware Support Matrix, And User-Space Packet Exchange Verified Under QEMU.

## Decision

1. **Dual-ID Intel Driver (`0x8086:0x100E` & `0x8086:0x10D3`) + `MC146818` RTC:**
   - Support Both QEMU `e1000` (`82540EM`) And `q35`'s Default `e1000e` (`82574L`) Over Shared `BAR0` MMIO Descriptor Rings While Accounting For Device-Specific `EERD` Register Layouts.
   - Add A Clean `MC146818` CMOS RTC Driver (`RtcClock.c`) Registered Under `DeviceDriver` And Document All Supported And Unsupported Hardware Explicitly In `Documentation/HardwareSupportMatrix.md`.
2. **Protocol Ordering & Separation:**
   - Implement Layer 2 (`Ethernet` + `ARP`), Layer 3 (`IPv4` + `ICMP`), Layer 4A (`UDP`), Layer 4B (`TCP`), Layer 5A (`DNS` Over `UDP`), And Layer 5B (`Socket` Handles) As Separate Modules Under `Kernel/Network/`.
3. **Deterministic Cooperative Polling (`100 Hz` PIT Wakeups):**
   - Because `q35` PCI `INTx` Pin Routing Requires ACPI `_PRT` Parsing Without IOAPIC Setup, Network Waits Drive `net_poll()` Cooperatively Around `sti; hlt; cli` Across `10 ms` PIT Ticks, Guaranteeing Reliable RX Delivery Without Unconfigured PCI Interrupt Dependencies.

## Consequences

- Kernel Networking And User-Space Socket Syscalls Work Deterministically Inside QEMU SLIRP Networks Without Host Root Privileges Or Unsupported Hardware Assumptions.
