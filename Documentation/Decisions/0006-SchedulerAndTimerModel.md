# ADR 0006: Preemptive Round-Robin Scheduler And PIC/PIT Timer

- **Status:** Accepted
- **Date:** 2026-12-10
- **Milestone:** Milestone 6

## Context

Milestone 6 Requires A Monotonic Platform Timer, Hardware IRQ Handling, Kernel Thread Creation, Assembly Context Switching, And Observable Multitasking In QEMU.

## Decision

1. **Dual `8259` PIC + `8253` PIT (`100 Hz`):**
   - Remap PIC IRQs To Vectors `32..47` And Drive Channel `0` Of The PIT At `100 Hz` Before Introducing Local APIC Or HPET Drivers In Milestone 7.
2. **Preemptive Round-Robin Scheduler (`20 ms` Quantum) + `scheduler_yield()`:**
   - Preempt Running Threads From Timer IRQ `0` After Sending `pic_send_eoi(0)` So Future Timer Interrupts Remain Unblocked Across Switches To Newly Created Threads.
3. **Unified `IF = 0` Context Switch Contract:**
   - Perform Every `context_switch()` With `IF = 0`, Ensuring Safe Stack Transitions Without Nested Timer Reentrancy.
4. **IRQ-Safe Spinlock Primitive:**
   - Provide `Spinlock` With `spinlock_acquire_irqsave()` / `spinlock_release_irqrestore()` Only For Shared Scheduler And Serial Diagnostic Synchronization.

## Consequences

- **Positive:**
  - Deterministic, Simple Context Switching Across Both Preemptive And Cooperative Paths.
  - Works Universally Across QEMU Virtual Hardware Without ACPI MADT Parsing Yet.
- **Negative / Limitations:**
  - Single-Core Scheduling Only Until Symmetric Multiprocessing (SMP) Is Added; `8259` PIC Will Later Be Superseded Or Supplemented By APIC In Milestone 7.
