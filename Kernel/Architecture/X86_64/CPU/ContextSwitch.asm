; DOS — Durgonix Operating System V1
; System V x86_64 Callee-Saved Context Switch And New Thread Trampoline

bits 64
default rel

section .text

global context_switch
global thread_trampoline
extern scheduler_thread_bootstrap

; void context_switch(uint64_t *out_old_rsp, uint64_t new_rsp)
; RDI = out_old_rsp, RSI = new_rsp
; Caller Must Hold Interrupts Disabled (IF = 0).
context_switch:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15

    mov [rdi], rsp
    mov rsp, rsi

    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

; Entry Point For Newly Created Kernel Threads After First context_switch.
thread_trampoline:
    cld
    sti
    call scheduler_thread_bootstrap

.unexpected_return:
    cli
    hlt
    jmp .unexpected_return
