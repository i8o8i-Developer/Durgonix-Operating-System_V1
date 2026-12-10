; DOS — Durgonix Operating System V1
; Ring 0 <-> Ring 3 Transition And SYSCALL/SYSRET Entry Stubs For x86_64

bits 64
default rel

section .bss
align 8
global g_syscall_kernel_rsp
global g_syscall_user_rsp

g_syscall_kernel_rsp: resq 1
g_syscall_user_rsp:   resq 1

section .text

global syscall_entry
global user_mode_enter
global user_return_to_kernel
extern syscall_dispatch

; Hardware SYSCALL Entry (CPL=0, IF=0 Via IA32_FMASK, RCX=User RIP, R11=User RFLAGS)
syscall_entry:
    mov [rel g_syscall_user_rsp], rsp
    mov rsp, [rel g_syscall_kernel_rsp]

    ; Build SyscallFrame Matching Kernel/Include/Syscall.h Layout.
    push qword [rel g_syscall_user_rsp] ; user_rsp
    push r11                            ; user_rflags
    push rcx                            ; user_rip
    push r15
    push r14
    push r13
    push r12
    push r11
    push r10
    push r9
    push r8
    push rbp
    push rdi
    push rsi
    push rdx
    push rcx
    push rbx
    push rax

    cld
    mov rdi, rsp
    call syscall_dispatch

    pop rax
    pop rbx
    pop rcx
    pop rdx
    pop rsi
    pop rdi
    pop rbp
    pop r8
    pop r9
    pop r10
    pop r11
    pop r12
    pop r13
    pop r14
    pop r15
    pop rcx                             ; Restore User RIP For SYSRET
    pop r11                             ; Restore User RFLAGS For SYSRET
    pop rsp                             ; Restore User RSP

    o64 sysret

; int64_t user_mode_enter(uint64_t entry_rip, uint64_t user_rsp, uint64_t *out_kernel_rsp)
; RDI = entry_rip, RSI = user_rsp, RDX = out_kernel_rsp
user_mode_enter:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15

    mov [rdx], rsp

    ; Build IRETQ Frame For Ring 3 (SS=0x1B, RSP=user_rsp, RFLAGS=0x202, CS=0x23, RIP=entry_rip).
    push qword 0x1B
    push rsi
    push qword 0x202
    push qword 0x23
    push rdi

    ; Scrub User-Visible General-Purpose Registers Before Entering Ring 3.
    xor rax, rax
    xor rbx, rbx
    xor rcx, rcx
    xor rdx, rdx
    xor rsi, rsi
    xor rdi, rdi
    xor rbp, rbp
    xor r8, r8
    xor r9, r9
    xor r10, r10
    xor r11, r11
    xor r12, r12
    xor r13, r13
    xor r14, r14
    xor r15, r15

    iretq

; void user_return_to_kernel(uint64_t saved_kernel_rsp, int64_t exit_status)
; RDI = saved_kernel_rsp, RSI = exit_status
user_return_to_kernel:
    cli
    mov rsp, rdi
    mov rax, rsi

    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
