#include "Idt.h"
#include "CpuControl.h"
#include "Serial.h"
#include "UserProcess.h"

#include <stddef.h>

static const char *const EXCEPTION_NAMES[IDT_EXCEPTION_COUNT] = {
    "#DE - Divide Error",
    "#DB - Debug",
    "NMI - Non-Maskable Interrupt",
    "#BP - Breakpoint",
    "#OF - Overflow",
    "#BR - BOUND Range Exceeded",
    "#UD - Invalid Opcode",
    "#NM - Device Not Available",
    "#DF - Double Fault",
    "Coprocessor Segment Overrun",
    "#TS - Invalid TSS",
    "#NP - Segment Not Present",
    "#SS - Stack-Segment Fault",
    "#GP - General Protection Fault",
    "#PF - Page Fault",
    "Reserved (Vector 15)",
    "#MF - x87 FPU Floating-Point Error",
    "#AC - Alignment Check",
    "#MC - Machine Check",
    "#XM - SIMD Floating-Point Exception",
    "#VE - Virtualization Exception",
    "#CP - Control Protection Exception",
    "Reserved (Vector 22)",
    "Reserved (Vector 23)",
    "Reserved (Vector 24)",
    "Reserved (Vector 25)",
    "Reserved (Vector 26)",
    "Reserved (Vector 27)",
    "#HV - Hypervisor Injection Exception",
    "#VC - VMM Communication Exception",
    "#SX - Security Exception",
    "Reserved (Vector 31)"
};

static void log_reg_pair(const char *left_name, uint64_t left_val,
                         const char *right_name, uint64_t right_val) {
    serial_write_string("  ");
    serial_write_string(left_name);
    serial_write_string(": ");
    serial_write_hex_u64(left_val);
    serial_write_string("  ");
    serial_write_string(right_name);
    serial_write_string(": ");
    serial_write_hex_u64(right_val);
    serial_write_line("");
}

static void log_page_fault_details(uint64_t error_code, uint64_t faulting_address) {
    bool is_present = (error_code & (1ULL << 0)) != 0ULL;
    bool is_write = (error_code & (1ULL << 1)) != 0ULL;
    bool is_user = (error_code & (1ULL << 2)) != 0ULL;
    bool is_rsvd = (error_code & (1ULL << 3)) != 0ULL;
    bool is_exec = (error_code & (1ULL << 4)) != 0ULL;

    serial_write_string("Page Fault Address (CR2): ");
    serial_write_hex_u64(faulting_address);
    serial_write_line("");
    serial_write_string("Page Fault Flags:");
    serial_write_string(is_present ? " PRESENT" : " NOT_PRESENT");
    serial_write_string(is_write ? " WRITE" : " READ");
    serial_write_string(is_user ? " USER" : " SUPERVISOR");
    if (is_rsvd) {
        serial_write_string(" RESERVED_BIT");
    }
    if (is_exec) {
        serial_write_string(" INSTR_FETCH");
    }
    serial_write_line("");

    serial_write_string("[DOS #PF DIAGNOSIS] ");
    serial_write_string(is_user ? "User " : "Supervisor ");
    if (is_exec) {
        serial_write_string("Instruction Fetch ");
    } else if (is_write) {
        serial_write_string("Write ");
    } else {
        serial_write_string("Read ");
    }
    serial_write_line(is_present ? "Violated Page Protection" : "Hit Non-Present Page");
}

void exception_dispatch(const InterruptFrame *frame) {
    cpu_disable_interrupts();

    if (!serial_is_initialized()) {
        (void)serial_initialize();
    }

    serial_write_line("");
    serial_write_line("========================================");
    serial_write_line("[DOS EXCEPTION] UNHANDLED CPU EXCEPTION");
    serial_write_line("========================================");

    if (frame == NULL) {
        serial_write_line("Fault Frame: <NULL>");
        cpu_halt_forever();
    }

    const char *label = (frame->vector < IDT_EXCEPTION_COUNT)
        ? EXCEPTION_NAMES[frame->vector]
        : "Unexpected Interrupt Vector";

    serial_write_string("Vector: ");
    serial_write_dec_u64(frame->vector);
    serial_write_string(" (");
    serial_write_string(label);
    serial_write_line(")");

    serial_write_string("Error Code: ");
    serial_write_hex_u64(frame->error_code);
    serial_write_line("");

    if (frame->vector == IDT_PAGE_FAULT_VEC) {
        log_page_fault_details(frame->error_code, cpu_read_cr2());
    }

    log_reg_pair("RIP   ", frame->rip, "CS    ", frame->cs);
    log_reg_pair("RFLAGS", frame->rflags, "RSP   ", frame->rsp);
    log_reg_pair("SS    ", frame->ss, "CR0   ", cpu_read_cr0());
    log_reg_pair("CR2   ", cpu_read_cr2(), "CR3   ", cpu_read_cr3());
    log_reg_pair("CR4   ", cpu_read_cr4(), "RAX   ", frame->rax);
    log_reg_pair("RBX   ", frame->rbx, "RCX   ", frame->rcx);
    log_reg_pair("RDX   ", frame->rdx, "RSI   ", frame->rsi);
    log_reg_pair("RDI   ", frame->rdi, "RBP   ", frame->rbp);
    log_reg_pair("R8    ", frame->r8, "R9    ", frame->r9);
    log_reg_pair("R10   ", frame->r10, "R11   ", frame->r11);
    log_reg_pair("R12   ", frame->r12, "R13   ", frame->r13);
    log_reg_pair("R14   ", frame->r14, "R15   ", frame->r15);

    if ((frame->cs & 3ULL) == 3ULL && user_process_get_active() != NULL) {
        serial_write_line("[DOS USER FAULT] Fault Originated In Ring 3; Terminating User Process Safely");
        user_process_abort_from_fault(frame->vector);
    }

    serial_write_line("[DOS EXCEPTION] System Halted.");
    cpu_halt_forever();
}
