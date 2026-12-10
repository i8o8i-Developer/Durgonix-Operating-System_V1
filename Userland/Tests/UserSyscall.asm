; DOS — Durgonix Operating System V1
; Minimal Ring 3 User-Space Startup And SYSCALL Stub

bits 64
default rel

section .text

global _start
global user_syscall3
extern user_main

_start:
    and rsp, -16
    call user_main

    ; Exit Cleanly With Return Value From user_main If Returned.
    mov rdi, rax
    mov rax, 3
    syscall

.hang:
    jmp .hang

; int64_t user_syscall3(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2)
; RDI = num, RSI = arg0, RDX = arg1, RCX = arg2
user_syscall3:
    mov rax, rdi
    mov rdi, rsi
    mov rsi, rdx
    mov rdx, rcx
    syscall
    ret
