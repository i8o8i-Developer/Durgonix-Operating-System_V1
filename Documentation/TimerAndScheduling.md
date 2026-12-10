# DOS V1 Timer, Hardware Interrupts, And Scheduling

## Platform Timer And Interrupt Controller

**DOS V1** Uses The Dual `8259` Programmable Interrupt Controller (PIC) And The `8253`/`8254` Programmable Interval Timer (PIT) As Its Initial Monotonic Time Source:

- **PIC Remapping:** Master PIC IRQs `0..7` Are Remapped To IDT Vectors `32..39`, And Slave PIC IRQs `8..15` Are Remapped To IDT Vectors `40..47`, Preventing Overlap With Architectural CPU Exceptions (`0..31`).
- **PIT Configuration:** Channel `0` (`0x40` Data, `0x43` Command) Runs In Square-Wave Mode (`0x36`) At `100 Hz` (`10 ms` Per Tick, Divisor `11931` From `1193182 Hz` Base Clock).
- **Monotonic Tick Source:** Each IRQ `0` (`Vector 32`) Increments A `64`-Bit Monotonic Tick Counter (`timer_get_ticks()`).

## Scheduler Design Choice

**DOS V1** Starts With A **Preemptive Round-Robin Kernel Scheduler** With Cooperative `scheduler_yield()` Support:

- **Why Preemptive Round-Robin:** Timer Preemption Guarantees Progress Across CPU-Bound Kernel Threads Without Requiring Explicit Yields, While `scheduler_yield()` Allows Voluntary Rescheduling When Waiting On Events.
- **Quantum:** `2` Ticks (`20 ms` At `100 Hz`) Per Thread Before Preemption.
- **Thread And Process Model:**
  - `KernelThread` Tracks Thread ID, Name, State (`THREAD_READY`, `THREAD_RUNNING`, `THREAD_TERMINATED`), Saved `RSP`, Heap-Allocated `16 KiB` Kernel Stack, Entry Point, Switch Count, And Tick Count.
  - `KernelProcess` Groups A Process ID, Name, `AddressSpace` Pointer, And Primary Thread Reference In Preparation For Milestone 9 User-Mode Processes.

## Assembly Context Switch (`ContextSwitch.asm`)

`context_switch(uint64_t *out_old_rsp, uint64_t new_rsp)` Saves Callee-Saved System V `x86_64` Registers (`RBP`, `RBX`, `R12`, `R13`, `R14`, `R15`), Stores `RSP` Into `*out_old_rsp`, Loads `new_rsp` Into `RSP`, Restores Those Registers For The Target Thread, And Returns Via `ret`.

All Context Switches Execute With Maskable Interrupts Disabled (`IF = 0`):

- Preempted Threads Resume Inside `interrupt_dispatch()`, Exit Through `isr_common_stub`, And Re-Enable `IF` Atomically Via `iretq`.
- Cooperatively Yielded Threads Resume Inside `scheduler_yield()` And Restore Their Saved `RFLAGS` Interrupt State.
- Newly Created Threads Enter `thread_trampoline`, Execute `sti`, And Call `scheduler_thread_bootstrap()`.
