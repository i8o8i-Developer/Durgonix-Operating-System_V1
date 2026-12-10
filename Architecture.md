# DOS V1 Architecture Overview

## System Design Philosophy

**DOS — Durgonix Operating System V1** Is A Monolithic `x86_64` Kernel Designed With Strict Separation Between Architecture-Specific Code, Bootloader Protocol Adapters, Hardware Drivers, And Architecture-Neutral Kernel Logic.

## Current Layered Architecture (Milestone 13 — Complete V1 Stack)

```text
+-------------------------------------------------------+
|                   UEFI Firmware (OVMF)                |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|      Custom UEFI Bootloader (Boot/Uefi/BOOTX64.EFI)     |
|        Zero Third-Party Bootloader (DOS Boot V1)        |
+-------------------------------------------------------+
                           |
                           v
+-------------------------------------------------------+
|   Boot Protocol Adapter (Kernel/Architecture/X86_64/  |
|               Boot/Entry.asm + DosBootAdapter.c)      |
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
|      Userland (Ring 3 C Runtime + Shell + Desktop)    |
|   Shell.elf + NetTest.elf + Desktop.elf (DosGfx/WM)   |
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
|  Hardware Drivers (Serial, PIT, RTC, Keyboard, Mouse,   |
|   Linear Framebuffer, PCI, AHCI DMA, E1000/E1000E)    |
+-------------------------------------------------------+
```

## Key Architectural Boundaries

1. **Bootloader Isolation & Self-Hosting:** `Boot/Uefi/UefiBoot.c` And `Boot/Uefi/BootJump.asm` Form A Freestanding PE32+ UEFI Application (`BOOTX64.EFI`) Producing The Versioned `BootInformation` (`DOS Boot Protocol V1`) Structure Validated By `Kernel/Architecture/X86_64/Boot/DosBootAdapter.c`. No Third-Party Bootloader Remains In The Stack.
2. **Architecture Isolation:** Low-Level `x86_64` Assembly (`Entry.asm`) And Port I/O Primitives (`PortIO.h`) Live Under `Kernel/Architecture/X86_64/`.
3. **Freestanding Contract:** Kernel Code Uses `-ffreestanding -fno-stack-protector -mno-red-zone -mcmodel=kernel` And Implements Its Own `memcpy`, `memset`, `memmove`, And `memcmp` In `Kernel/Core/FreestandingRuntime.c`.
