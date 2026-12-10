# ADR 0009: SYSCALL/SYSRET ABI And Ring 3 Fault Containment

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 9

## Context

Milestone 9 Introduces Ring `3` User-Mode Execution, A Versioned System Call ABI, Strict User-Memory Validation, ELF64 Loading, And Fault Isolation Between User Programs And The Kernel.

## Decision

1. **Use `SYSCALL`/`SYSRET` With `IA32_STAR` Selector Arithmetic:**
   - Configure `IA32_STAR[47:32] = 0x0008` (`SYSCALL -> CS=0x08, SS=0x10`) And `IA32_STAR[63:48] = 0x0010` (`SYSRET -> SS=0x1B, CS=0x23`), Matching The GDT Layout Established In Milestone 2.
2. **Enter Initial Ring 3 Execution Via `IRETQ`:**
   - Zero All User-Visible General-Purpose Registers And Enter The ELF64 Entry Point Via `IRETQ` With `RFLAGS = 0x202` (`IF = 1`), `CS = 0x23`, And `SS = 0x1B`.
3. **Contain Ring 3 Exceptions Without Halting The Kernel:**
   - In `exception_dispatch()`, Inspect `(frame->cs & 3ULL) == 3ULL`. User-Space Faults Log Diagnostic Details, Switch Back To `g_kernel_address_space`, And Abort To Kernel Control Rather Than Halting The Machine.
4. **Enforce Page-By-Page User Buffer Validation:**
   - Validate Every Page Of User Pointers Passed To System Calls Via `vmm_translate()` (`PTE_PRESENT | PTE_USER`) Before Kernel Access.

## Consequences

- **Positive:**
  - Fast, Architectural `x86_64` Syscall Path With Clean ABI Versioning.
  - Faulting Or Malicious User Programs Cannot Read Kernel Memory Or Crash The Kernel.
- **Negative / Limitations:**
  - `user_process_run()` Executes One Foreground User Process Synchronously Until Milestone 10 Integrates Multi-Process User Scheduling And Shell Spawning.
