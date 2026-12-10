; DOS — Durgonix Operating System V1
; Architecture Entry Stub For x86_64 Long Mode

bits 64
default rel

section .text

global kernel_entry
global cpu_halt_forever
extern limine_adapter_start

kernel_entry:
    ; Ensure interrupts stay masked until Milestone 2 configures an IDT.
    cli

    ; System V x86_64 ABI requires DF=0 before entering any C function.
    cld

    ; Align RSP to 16 bytes before 'call', so the callee sees RSP % 16 == 8.
    and rsp, -16
    call limine_adapter_start

cpu_halt_forever:
    cli
.halt_loop:
    hlt
    jmp .halt_loop
