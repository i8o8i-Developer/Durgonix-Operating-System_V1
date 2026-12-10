# CPU State, GDT, And IDT Architecture

## Entry CPU State Under Limine (`x86_64`)

When The Bootloader Transfers Control To `kernel_entry`, The Processor Is Guaranteed To Be In The Following Architectural State:

- **Operating Mode:** 64-Bit Long Mode (`IA32_EFER.LME = 1`, `IA32_EFER.LMA = 1`, `CR0.PG = 1`, `CR0.PE = 1`).
- **Interrupts:** Maskable Interrupts Disabled (`RFLAGS.IF = 0`).
- **Descriptors:** Limine Installs A Temporary 64-Bit GDT, But Does Not Provide A Kernel-Owned GDT, TSS, Or IDT.
- **Stack:** A Valid Bootloader-Allocated Stack Is Mapped In Higher-Half Memory (`RSP` Aligned To 16 Bytes At Entry).

Because The Bootloader's GDT Is Temporary And Could Be Overwritten Once Bootloader-Reclaimable Memory Is Reused In Milestone 3, The Kernel Installs Its Own GDT, TSS, And IDT Immediately During Milestone 2 Initialization.

## Global Descriptor Table (GDT) And Task State Segment (TSS)

In 64-Bit Long Mode, Segmentation Base And Limit Fields For Code And Data Segments Are Mostly Ignored (`Flat 0` Addressing), But Segment Selectors Still Control:

1. **Current Privilege Level (CPL):** Ring 0 (`Kernel`) Versus Ring 3 (`User`).
2. **Code Mode Bits:** `L = 1, D = 0` Marks 64-Bit Code Execution.
3. **TSS Descriptor (16 Bytes):** Holds `RSP0` For Privilege-Level Transitions And `IST1..IST7` Dedicated Interrupt Stacks.

### DOS V1 GDT Layout

| Selector | Index | Entry Size | Type | Privilege | Purpose |
|---|---|---|---|---|---|
| `0x00` | 0 | 8 Bytes | Null | — | Mandatory Null Descriptor |
| `0x08` | 1 | 8 Bytes | Code (`L=1`) | Ring 0 | Kernel 64-Bit Code (`GDT_KERNEL_CODE_SELECTOR`) |
| `0x10` | 2 | 8 Bytes | Data | Ring 0 | Kernel Data And Stack (`GDT_KERNEL_DATA_SELECTOR`) |
| `0x18` | 3 | 8 Bytes | Data | Ring 3 | User Data (`GDT_USER_DATA_SELECTOR`) |
| `0x20` | 4 | 8 Bytes | Code (`L=1`) | Ring 3 | User 64-Bit Code (`GDT_USER_CODE_SELECTOR`) |
| `0x28` | 5–6 | 16 Bytes | System TSS | Ring 0 | 64-Bit TSS (`GDT_TSS_SELECTOR`) |

Placing User Data (`0x18`) Immediately Before User Code (`0x20`) Matches The `x86_64` `SYSRET` Instruction Selector Arithmetic Required In Milestone 9.

Reloading The GDT In 64-Bit Mode Cannot Use A Direct `jmp 0x08:label` Because Immediate Far Jumps Are Not Encoded In 64-Bit Mode. Instead, `gdt_flush` Pushes The New Code Selector (`0x08`) And Return Address Onto The Stack And Executes `retfq`, Then Reloads `DS`, `ES`, `FS`, `GS`, And `SS` With `0x10`, Followed By `ltr` To Activate The TSS (`0x28`).

## Interrupt Descriptor Table (IDT)

The IDT Contains `256` 16-Byte `IdtGateDescriptor64` Entries (`4096` Bytes Total):

- **Vectors `0` – `31`:** Architectural CPU Exceptions (`#DE` Divide Error Through `#SX` Security Exception).
- **Vectors `32` – `255`:** Bound To A Safe Spurious Interrupt Stub Until Hardware IRQs And System Calls Are Configured.
- **Double Fault (`#DF`, Vector `8`) IST1:** Uses `IST = 1` Pointing To A Dedicated `8 KiB` Static Stack (`g_double_fault_stack`) Inside The TSS So Even A Kernel Stack Overflow Produces A Readable Diagnostic Dump Instead Of A Triple Fault Reset.

## Fault-Diagnostic Path

1. CPU Pushes `SS`, `RSP`, `RFLAGS`, `CS`, `RIP`, And (For Specific Vectors) An Error Code.
2. Vector-Specific Assembly Stub In `InterruptStubs.asm` Normalizes The Stack By Pushing A `0` Error Code For Exceptions Without Hardware Error Codes, Then Pushes The Vector Number And All `15` General-Purpose Registers (`RAX`..`R15`).
3. `isr_common_stub` Clears `DF` (`cld`) And Calls `exception_dispatch(const InterruptFrame *frame)` In `Exceptions.c`.
4. `exception_dispatch()` Logs The Vector Name, Mnemonic, Error Code, Control Registers (`CR0`, `CR2`, `CR3`, `CR4`), Instruction Pointer, Stack State, And All General-Purpose Registers To COM1, Then Halts Permanently Via `cpu_halt_forever()`.
