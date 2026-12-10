; DOS — Durgonix Operating System V1
; Architecture Entry Stub For x86_64 Long Mode (DOS Boot Protocol V1)

bits 64
default rel

section .text

global kernel_entry
global cpu_halt_forever
extern dos_boot_adapter_start

kernel_entry:
    ; Ensure Interrupts Stay Masked Until Kernel IDT Initialization.
    cli

    ; System V x86_64 ABI Requires DF=0 Before Entering Any C Function.
    cld

    ; Preserve RDI (BootInformation * Handoff Pointer) And Align RSP To 16 Bytes.
    and rsp, -16
    call dos_boot_adapter_start

cpu_halt_forever:
    cli
.halt_loop:
    hlt
    jmp .halt_loop
