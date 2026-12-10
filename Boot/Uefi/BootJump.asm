; DOS — Durgonix Operating System V1
; Custom UEFI Bootloader Trampoline (MS x64 ABI -> System V x86_64 Kernel Entry)

bits 64
default rel

section .text

global dos_uefi_jump_to_kernel
global ___chkstk_ms

; void __attribute__((ms_abi)) dos_uefi_jump_to_kernel(
;     uint64_t pml4_phys,         /* RCX */
;     uint64_t boot_info_virt,    /* RDX -> RDI */
;     uint64_t kernel_stack_top,  /* R8  -> RSP */
;     uint64_t kernel_entry_rip   /* R9  -> JMP Target */
; )
dos_uefi_jump_to_kernel:
    cli
    mov cr3, rcx
    mov rsp, r8
    mov rdi, rdx
    xor rbp, rbp
    jmp r9

; Minimal Stack-Probe Stub Satisfying PE32+ GCC References If Emitted.
___chkstk_ms:
    ret
