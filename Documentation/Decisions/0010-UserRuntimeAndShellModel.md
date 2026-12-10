# ADR 0010: User-Space C Runtime, Nested `SYS_EXEC`, And Ring 3 Interactive Shell

- **Status:** Accepted
- **Milestone:** Milestone 10 — User-Space Runtime And Shell

## Context

Milestone 9 Delivered Ring `3` ELF64 Execution And `SYSCALL`/`SYSRET` Protection. Milestone 10 Requires A Minimal User-Space C Runtime (`_start`, Exit Handling, Helpers) And An Interactive Command-Line Shell Running Entirely In User Space With Commands (`help`, `clear`, `meminfo`, `reboot`, Plus Program Execution And Filesystem Inspection) And Demonstrated Fault Isolation When A User Program Crashes.

## Decision

1. **Shared Freestanding User Runtime (`Userland/Runtime/`):**
   - Consolidate `_start`, `SYS_EXIT` Fallthrough, `user_syscall0..3`, String/Memory Helpers, Formatted Numeric Printing, And Line-Buffered Console I/O Into One Reusable Runtime Linked By `/System/HelloUser.elf`, `/System/FaultUser.elf`, And `/System/Shell.elf`.
   - Keep `user_main(void)` As The Defined C Entry Point For All DOS V1 User Programs.
2. **Synchronous Nested `ActiveUserProcess` Via `SYS_EXEC`:**
   - Extend `user_process_run_from_vfs()` To Save And Restore The Calling Parent `ActiveUserProcess` Pointer, `TSS.RSP0`, `g_syscall_kernel_rsp`, And Parent `CR3` Around Child Execution.
   - Because Each Process Owns Its Own Lower-Half `AddressSpace`, Both The Shell And Any Launched Child ELF Can Link At `0x400000` Without Address Collisions.
   - When A Child Faults (`#PF`/`#UD`), Only The Child Is Torn Down And Control Returns Cleanly To The Parent Shell's `SYS_EXEC` Caller.
3. **Interactive Console Input (`IRQ4` COM1 + `IRQ1` PS/2):**
   - Add A `512`-Byte `IRQ4`-Driven Receive Ring Buffer To `Serial.c` After `pic_initialize()` And `idt_initialize()` So Multi-Byte Serial Commands Never Overflow The `16550A` `16`-Byte Hardware FIFO.
   - Implement `SYS_READ` (`fd = 0`) Checking Both `keyboard_read_char()` And `serial_try_read_char()` With Low-Power `hlt` Waits Until Data Arrives.

## Consequences

- Shell Logic, Command Parsing, Prompt Formatting, And Built-In Command Handling Live `100%` In Ring `3` (`Userland/Shell/Shell.c`).
- Automated QEMU Testing Feeds Real Commands Over `COM1` Serial Stdin, Exercising The Authentic Ring `3` -> `SYS_READ` -> `SYS_EXEC` -> Fault-Recovery Path End To End.
