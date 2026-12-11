# DOS V1 Testing Strategy And Verification Matrix

**Project:** DOS — Durgonix Operating System V1  
**Audit Phase:** Phase 2 — System Stabilization & Release Engineering  
**Principle:** Never Mark Untested Components As Complete, Never Hide Failed Tests, And Separate Production Boot Paths From Destructive Verification Harnesses.

---

## 1. Current Testing Inventory & Empirical Coverage Gaps

### 1.1 Existing Automated Verification Suite

The Baseline `Makefile` Defines Six QEMU Verification Targets Driven By `Scripts/`:

| Target Command | Backing Script / Harness | Scope Verified Today | Pass/Fail Signal Quality |
| :--- | :--- | :--- | :--- |
| `make test` | Inline `Makefile` `grep` Checks Over `Scripts/TestShellQEMU.sh` (`shell` Mode) | Boot From ISO -> All Self-Tests (`PMM`, `VMM`, `Heap`, `Sched`, `Drivers`, `Net`, `DFS`, `User`) -> Ring 3 Shell (`NetTest.elf`, `Desktop.elf` Splash/Terminal `help` & `PixelVerify`, `FaultUser.elf` Recovery) | 41 Serial Marker Assertions; Single-Case Smoke Only |
| `make test-disk-boot` | Inline `Makefile` QEMU OVMF Invocation On `DOSBootableDisk.img` | GPT Hybrid Disk Boot Without Optical ISO (`DOSBootableDisk.img` ESP + DFS Partition) | Confirms Bootloader & Kernel Handoff; No Post-Reboot FS Persistence Diff |
| `make test-boot-fail` | Inline `Makefile` QEMU Invocation On `FailEsp.img` (No Kernel File) | Missing `\boot\Kernel.elf` And `\boot\Kernel.bak` Negative UEFI Boot Test | Confirms Bootloader Emits Recoverable Error Diagnostic; Does Not Fuzz Malformed ELF Headers |
| `make test-reboot` | `Scripts/TestShellQEMU.sh` (`reboot` Mode) + `Makefile` Marker Check | Shell `reboot` Command Warm Reset Path (`[DOS POWER] Reboot Requested Via System Call`) | Verifies Reboot Trigger Marker On Serial Log |
| `make test-pagefault` | `Makefile` Build With `-DDOS_TEST_FAULT_PF` + `Scripts/RunQEMU.sh` | Deliberate Unmapped Supervisor Write Fault (`0x0000000060000000`) -> CR2 Diagnostic & Halt | Confirms `#PF` IDT Trap Dispatch And Halt |
| `make test-exception` | `Makefile` Build With `-DDOS_TEST_FAULT_UD` + `Scripts/RunQEMU.sh` | Deliberate Invalid Opcode (`#UD`, Vector `6`) Fault -> Register Dump & Halt | Confirms `#UD` IDT Trap Dispatch And Halt |

**Last Verified Execution Baseline (`c02d419`, Pre-Documentation Edits):** All Six Targets Passed With Exit Code `0`.

### 1.2 Critical Testing Blind Spots Discovered In Audit

| Missing Test Domain | Current Gap / Defect | Risk Exposed By Audit |
| :--- | :--- | :--- |
| **Security & Boundary Tests** | Zero Adversarial Syscall Tests (`SYS_FS_LIST` Short Count, Non-Canonical Pointers, Kernel-Space Pointer Forging, Overlong Paths, Null Buffers) | **P0 Kernel Heap Read/User Memory Corruption Uncaught (`Syscall.c:328-367`)** |
| **ELF64 Malformed Input Fuzzing** | Only Valid Compiler-Generated ELFs Tested; No Overlapping `PT_LOAD`, Out-Of-Range `e_entry`, `PF_W \| PF_X`, Or Stack-Guard Clobbering ELFs | **P0 Arbitrary Ring 3 -> Ring 0 W^X/Stack Guard Bypass (`ElfLoader.c:142-208`)** |
| **Deep Recursive `SYS_EXEC` Stress** | Only Depth-1 (`Shell` -> `HelloUser`) Tested | **P0 Kernel Stack Exhaustion Via Self-Exec Chain (`UserProcess.c:97, 141-169`)** |
| **Preemptive Scheduler & Concurrency** | No Compute-Bound Multi-Thread Preemption Test (Worker Threads Call `sched_yield`); `scheduler_on_timer_tick` Unwired Goes Unnoticed | **Scheduler Preemption Completely Non-Functional (`Scheduler.c:167`)** |
| **Memory & Heap Stress Tests** | No Randomized `kmalloc`/`kfree` Fragmentation Loop, OOM Recovery Across Subsystems, Or Multi-Process Address Space Teardown Leak Check | Latent Leaks & Fragmentation Failures Hidden |
| **DFS Crash / Edge Integrity** | No Power-Loss Mid-Write Rollback Test, Full-Disk (`ENOSPC`) Exhaustion Check, Or Deep Directory/Max-Inode Exhaustion Test | Silent Metadata Corruption Risk On Edge Capacities |
| **Network Torture / TCP / UDP Burst** | `NetTest.elf` Tests Single Success Packets Only; Overwriting `UdpQueue` Under Flood Or Re-Ordered TCP Segments Never Exercised | Packet Overwrite Data Corruption (`Udp.c:155-173`) |
| **GUI / `Desktop.elf` Interactive Coverage** | `make test` Verifies Splash, `PixelVerify=PASS`, And Automated Terminal `help` Marker; Interactive Mouse Drag, File Explorer Clicks, System Monitor Live Graph, And Failed/Locked Login Flows Are Not Exercised Headlessly | UI Widget & Mouse Event Regressions Only Caught Manually In GTK/VBox Windows |
| **Non-Destructive Boot Guarantee** | `DriversTest.c:73-87` And `FileSystemTest.c:82-166` Mutate User Disk Sectors/Directories Unconditionally On Every Normal Boot | **User Disk Corruption On Every Real Boot** |
| **Deterministic Machine-Readable Reports** | Scripts Print Free-Form Text To Stdout; No TAP / JUnit XML / Structured JSON Report Artifact Archived Per Run | No Regression Trend Tracking Or Artifact Traceability |

---

## 2. Target Phase 2 Testing Pyramid

```
                   +------------------------------------+
                   |  Layer 4: System & Soak QEMU E2E   |  Desktop Launch, Auth, Reboot Loops, Disk Persistence
                   +------------------------------------+
                +------------------------------------------+
                |  Layer 3: Adversarial & Regression Suite |  Evil Syscalls, Bad ELFs, UDP Floods, Full-Disk
                +------------------------------------------+
             +------------------------------------------------+
             |  Layer 2: Kernel Subsystems & Stress Harness   |  Preemptive Sched, Heap Chaos, VFS Consistency, Net
             +------------------------------------------------+
          +------------------------------------------------------+
          |  Layer 1: Host Unit Tests (Format, Parser, Security) |  ELF Parser Validation, DFS Image Packing, Path Rules
          +------------------------------------------------------+
```

---

## 3. Mandatory Phase 2 Test Implementations

### 3.1 Decouple Destructive Self-Tests From Production Boot (`KernelMain.c`)

- **Requirement:** Normal Boot (`KernelMain.c` Default) Must Perform **Read-Only** Hardware Health Checks And Immediately Mount `DFS V1` Read-Write Without Overwriting LBA `1..2` Or Mutating `/User`.
- **Self-Test Mode:** Dedicated Make/Boot Configuration (`DOS_KERNEL_SELFTEST=1` Or UEFI Command-Line Option) Enables Full `PMM`, `VMM`, `Heap`, `Sched`, `Drivers`, `Net`, `DFS`, And `User` Regression Suites Against Ephemeral/Scratch QEMU Disk Copies.

### 3.2 Host-Side Unit Tests (`make test-unit` — New Target)

Run Fast C Unit Tests Compiled With Host `gcc -fsanitize=address,undefined` Against Pure Logic Modules:
1. `MakeDfsImage` Path Normalization, Name Length Truncation Prevention (`MAX_NAME`), And Superblock Checksum Validation.
2. ELF64 Validation Function Unit Tests: Integer Overflows (`p_vaddr + p_memsz`), Overlapping Segments, Guard-Page Intersections, Unaligned Sizes, `W^X`, And Entry-Point Bounds.
3. Syscall Range/Alignment Validation Helpers & String Bounded-Copy Helpers.

### 3.3 Kernel Security & Regression Suite (`make test-security` — New Target)

Dedicated Userland Negative Test Binary (`SecurityTest.elf`) Triggered Inside CI Verification:
1. **`SYS_FS_LIST` Buffer Torture:** Pass `Count = 0`, `Count = 1`, `MaxEntries = 0xFFFFFFFF`, And Kernel Address Buffers; Assert `DOS_ERR_INVALID_ARGUMENT` Or Exact Truncation With Zero Corruption.
2. **Syscall Pointer Boundary Torture:** Pass `NULL`, `0x00007FFFFFFFFFF0` (Crossing Canonical Edge), `0xFFFFFFFF80000000` (Higher-Half Kernel), And `VMM_HHDM_OFFSET` Pointers To `SYS_READ`, `SYS_WRITE`, `SYS_FS_OPEN`, `SYS_NET_SEND`, `SYS_MAP_FRAMEBUFFER`.
3. **Malformed ELF Execution Rejection:** Attempt `SYS_EXEC` On Test Fixtures With (A) `PF_W | PF_X` Segment, (B) Stack-Guard Overlap (`0x7FFFFFFF9000`), (C) Overlapping `PT_LOAD` Segments, (D) `e_entry` Outside `PF_X`. All Must Return Negative Error Without Killing Shell Or Leaking PMM Frames.
4. **Recursive `SYS_EXEC` Depth Limit:** Spawn Chain Beyond Max Nesting Depth (`>= 8`); Assert Clean Bounded Rejection Rather Than Kernel Stack `#DF` Crash.

### 3.4 Concurrency, Stress & Reliability Suite (`make test-stress` — New Target)

1. **True Preemptive Scheduler Proof:** Launch Two CPU-Bound Ring 0 Threads Without Any Explicit `sched_yield()`; Verify Both Advance Incrementally Under `100 Hz` PIT Preemption Within 50 Ticks.
2. **Allocator & VFS Stress Loop:** 1,000+ Randomized `kmalloc`/`kfree` Allocations (16 B..16 KiB) Checking Free Byte & Block Conservation, Plus PMM Frame Leak Diff Before/After Process Lifecycle (`Delta == 0`).
3. **DFS Capacity & Remount Consistency:** Fill Test Partition To `ENOSPC`, Delete Every Even File, Remount Read-Write, Verify Remaining File SHA/Checksums Match Byte-For-Byte.
4. **Network Burst Queue Integrity:** Blast 64 Back-To-Back UDP Packets To Mock Echo Server Checking Sequence Ordering & Zero Ring Buffer Corruption Under Saturation.

### 3.5 Reproducible Report Generation (`Build/Reports/`)

Add A Unified `Scripts/RunAllTests.sh` Runner (Orchestrating All Targets) To Emit:
- `Build/Reports/TestSummary.md` (Human-Readable Pass/Fail/Skipped Counts, Timings, Commit Hash, QEMU Version)
- `Build/Reports/SerialLogs/<Target>.log` (Archived Raw Serial Capture Per Failure Or Pass For Evidence)

---

## 4. Release Gate Verification Status

Executed `make test-all` (`Scripts/RunAllTests.sh`) Against Post-Wave-4 Source Code With **10 Passed, 0 Failed, 0 Skipped**:
1. `test-unit` (`2s`): ASan/UBSan C11 Unit Suite (`Tests/HostUnitTests.c`) — **PASS**.
2. `test` (`89s`): Destructive Scratch-Disk Kernel + Shell + Desktop + Network Suite — **PASS**.
3. `test-security` (`11s`): Ring-3 `/System/SecurityTest.elf` + `/System/DepthBomb.elf` Syscall & Recursion Bounds — **PASS**.
4. `test-stress` (`96s`): 1,000-Cycle Heap Churn, 10-Cycle Exec Frame Conservation, UDP Saturation — **PASS**.
5. `test-bench` (`93s`): Calibrated `RDTSC` Kernel Micro-Benchmarks — **PASS**.
6. `test-disk-boot` (`12s`), `test-boot-fail` (`13s`), `test-reboot` (`38s`), `test-pagefault` (`44s`), `test-exception` (`46s`) — **ALL PASS**.
7. Default Non-Destructive Build Re-Restored Cleanly At Completion (`Build/DOSV1.iso`, `Build/DOSBootableDisk.img`, `Build/TestDisk.vdi`).
