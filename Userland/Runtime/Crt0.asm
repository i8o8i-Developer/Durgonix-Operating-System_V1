; DOS — Durgonix Operating System V1
; Ring 3 User-Space C Runtime Startup (_start) And SYSCALL Wrappers

bits 64
default rel

section .text

global _start
global user_syscall0
global user_syscall1
global user_syscall2
global user_syscall3
global user_syscall4
extern user_main

_start:
    xor rbp, rbp
    and rsp, -16
    call user_main

    ; Terminate Cleanly With Exit Status Returned By user_main.
    mov rdi, rax
    mov rax, 3
    syscall

.hang:
    pause
    jmp .hang

; int64_t user_syscall0(uint64_t num)
user_syscall0:
    mov rax, rdi
    syscall
    ret

; int64_t user_syscall1(uint64_t num, uint64_t arg0)
user_syscall1:
    mov rax, rdi
    mov rdi, rsi
    syscall
    ret

; int64_t user_syscall2(uint64_t num, uint64_t arg0, uint64_t arg1)
user_syscall2:
    mov rax, rdi
    mov rdi, rsi
    mov rsi, rdx
    syscall
    ret

; int64_t user_syscall3(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2)
user_syscall3:
    mov rax, rdi
    mov rdi, rsi
    mov rsi, rdx
    mov rdx, rcx
    syscall
    ret

; int64_t user_syscall4(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2, uint64_t arg3)
user_syscall4:
    mov rax, rdi
    mov rdi, rsi
    mov rsi, rdx
    mov rdx, rcx
    mov r10, r8
    syscall
    ret
