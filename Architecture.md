# DOS V1 Architecture Overview

## System Design Philosophy

**DOS — Durgonix Operating System V1** Is A Monolithic `x86_64` Kernel Designed With Strict Separation Between Architecture-Specific Code, Bootloader Protocol Adapters, Hardware Drivers, And Architecture-Neutral Kernel Logic.

## Current Layered Architecture (Milestone 11)

```text
+-------------------------------------------------------+
|                   UEFI Firmware (OVMF)                |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|      Temporary Bootloader (Limine v9.x Boot Protocol) |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|   Boot Protocol Adapter (Kernel/Architecture/X86_64/  |
|                Boot/Entry.asm + LimineAdapter.c)      |
+-------------------------------------------------------+
                           |
                           v  BootInformation (Bootloader-Agnostic)
+-------------------------------------------------------+
|  Architecture CPU & Interrupt Layer (X86_64/CPU/ &    |
|   Interrupts/: GDT, TSS, IDT, PIC, CPUID, ContextSw)  |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|    Memory Management (Kernel/MemoryManagement/:       |
|       PMM Frame Bitmap + 4-Level VMM + Kernel Heap)   |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|  Process & Device Drivers (Scheduler + Registry +     |
|    Serial + PIT Timer + PS/2 Keyboard + PCI + AHCI)   |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|  Storage & Networking (FileSystem/: VFS + DFS V1 |        |
|    Network/: Ethernet, ARP, IPv4, UDP, TCP, DNS, Socket) |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|  User Mode & Syscall Boundary (ProcessManagement/:    |
|   UserEntry.asm, Syscall.c, ElfLoader.c, UserProcess) |
+-------------------------------------------------------+
                           |  SYSCALL / SYSRET (ABI v1)
                           v
+-------------------------------------------------------+
|          Userland (Ring 3 C Runtime + ELF64 Shell)    |
|   Userland/Runtime/ (Crt0, Syscalls, I/O) + Shell.c   |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|       Kernel Core (Kernel/Core/KernelMain.c,          |
|         Panic.c, FreestandingRuntime.c)               |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|  Hardware Drivers (Serial, PIT, RTC, Keyboard, PCI,     |
|    AHCI SATA DMA, Intel E1000/E1000E NIC)               |
+-------------------------------------------------------+
```

## Key Architectural Boundaries

1. **Bootloader Isolation:** Only `Kernel/Architecture/X86_64/Boot/LimineAdapter.c` Includes `limine.h`. It Translates Limine Responses Into A Kernel-Owned `BootInformation` Structure Defined In `Kernel/Include/BootInfo.h`. Replacing Limine With A Custom UEFI Bootloader In Milestone 13 Will Only Require Replacing This Adapter.
2. **Architecture Isolation:** Low-Level `x86_64` Assembly (`Entry.asm`) And Port I/O Primitives (`PortIO.h`) Live Under `Kernel/Architecture/X86_64/`.
3. **Freestanding Contract:** Kernel Code Uses `-ffreestanding -fno-stack-protector -mno-red-zone -mcmodel=kernel` And Implements Its Own `memcpy`, `memset`, `memmove`, And `memcmp` In `Kernel/Core/FreestandingRuntime.c`.
