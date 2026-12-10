; DOS — Durgonix Operating System V1
; Architecture Entry Stub For x86_64 Long Mode

bits 64
default rel

section .text

global kernel_entry
global cpu_halt_forever
extern limine_adapter_start

kernel_entry:
    ; Ensure Interrupts Stay Masked Until Milestone 2 Configures An IDT.
    cli

    ; System V x86_64 ABI Requires DF=0 Before Entering Any C Function.
    cld

    ; Align RSP To 16 Bytes Before 'call', So The Callee Sees RSP % 16 == 8.
    and rsp, -16
    call limine_adapter_start

cpu_halt_forever:
    cli
.halt_loop:
    hlt
    jmp .halt_loop
