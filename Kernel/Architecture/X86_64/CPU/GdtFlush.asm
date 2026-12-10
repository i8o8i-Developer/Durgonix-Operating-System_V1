; DOS — Durgonix Operating System V1
; GDT And TSS Descriptor Reload Helpers For x86_64 Long Mode

bits 64
default rel

section .text

global gdt_flush
global tss_flush

; void gdt_flush(const GdtPointer *gdtr, uint16_t code_selector, uint16_t data_selector)
; RDI = gdtr, SI = code_selector, DX = data_selector
gdt_flush:
    lgdt [rdi]

    mov ax, dx
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    ; Immediate Far Jumps Do Not Exist In 64-Bit Mode; Reload CS Via Far Return.
    movzx rsi, si
    push rsi
    lea rax, [rel .reload_cs]
    push rax
    retfq

.reload_cs:
    ret

; void tss_flush(uint16_t tss_selector)
; DI = tss_selector
tss_flush:
    ltr di
    ret
