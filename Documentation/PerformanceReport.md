# DOS V1 Performance Audit And Benchmark Report

**Project:** DOS — Durgonix Operating System V1  
**Audit Phase:** Phase 2 — System Stabilization & Release Engineering  
**Baseline Commit Hardware Target:** QEMU `q35` (`qemu64`, `256 MiB` RAM, OVMF 4M UEFI, AHCI SATA `TestDisk.img`, Intel `e1000e` NIC)  
**Benchmark Integrity Policy:** Zero Synthesized Numbers; All Empirical Measurements Are Timestamped From Real QEMU Execution, While Un-Instrumented Sub-Millisecond Micro-Benchmarks Are Explicitly Marked `Not Yet Instrumented`.

---

## 1. Executive Summary

End-To-End Cold Boot Performance In QEMU (`q35` + OVMF) Reaches Kernel Entry In **1.600 Seconds**, Completes All Eight Kernel Self-Test Suites (`PMM`, `VMM`, `Heap`, `Sched`, `Drivers`, `Net`, `DFS`, `User`) In **1.692 Seconds**, Displays The Graphical Login Screen At **5.557 Seconds**, And Completes The Authenticated Desktop Render At **5.650 Seconds**. Code Footprint Remains Compact At **117,540 Bytes** Of Kernel `.text` Inside A **352,960-Byte** `Kernel.elf` Binary.

However, Algorithmic Inspection Across Memory Management, Interrupt Dispatch, Storage DMA, Networking, And Framebuffer Rendering Reveals High-Leverage Performance Bottlenecks And Complete Absence Of `RDTSC` / PIT Micro-Benchmark Instrumentation.

---

## 2. Empirical End-To-End Boot Timeline (Measured)

Measured Read-Only On Host WSL2 `Ubuntu-24.04` Driving QEMU `8.2.2` (`q35`, `256M`, OVMF UEFI, `-display none`, `-serial stdio`) Via Timestamped Serial Log Capture:

| Elapsed Time | Delta From Previous | Boot Stage / Kernel Log Event | Observations |
| :--- | :--- | :--- | :--- |
| `1.479s` | `+1.479s` | `[DOS BOOTLOADER] DOS Custom UEFI Bootloader V1.0.0 Started (No Limine)` | OVMF SEC/DXE/BDS Optical Initialization |
| `1.600s` | `+0.121s` | `[DOS] Kernel Entry Reached` | Custom PE32+ ELF64 Load + 4-Level Paging + `ExitBootServices` |
| `1.910s` | `+0.310s` | `[DOS PMM TEST] PASS: Verified 53537 Allocatable Frames, Boundary Rejections, And Full Release` | Early Serial, GDT/IDT, CPUID, E820 Map Dump, Full Bitmap Test |
| `2.113s` | `+0.203s` | `[DOS SCHED TEST] PASS: Verified 3 Threads, Register Context, And 17 PIT Ticks` | Includes ~17–20 PIT Ticks At 100 Hz (`10 ms` Period) |
| `2.495s` | `+0.382s` | `[DOS DRIVERS TEST] PASS: Verified Serial, Timer, Keyboard, PCI, And AHCI Block I/O` | PCI Scan + AHCI Port Reset + COM1/RTC/NIC Init + Block Test |
| `2.553s` | `+0.058s` | `[DOS NET TEST] PASS: Verified E1000/E1000E, ARP, IPv4/ICMP, RTC, And Socket Diagnostics` | Link Wait + ARP + Gateway Ping (`10.0.2.2` RTT `0 ms`) |
| `2.749s` | `+0.196s` | `[DOS DFS TEST] PASS: Read-Write Create, 70000-Byte Indirect I/O, Truncate, Remove, And Remount` | Read-Only Check + 70,000-Byte Indirect Write/Verify/Remount |
| `3.292s` | `+0.543s` | `[DOS USER TEST] PASS: Verified Ring 3 ELF64 Execution, Syscall ABI, Pointer Validation, And Fault Isolation` | Ring 3 Hello ELF + Intentional `#PF` Isolation + Shell Boot |
| `5.557s` | `+2.265s` | `[DOS DESKTOP] Login Screen Ready` | Includes 44-Frame Boot Splash Animation (~42 ms/Frame ≈ `1.85s`) |
| `5.650s` | `+0.093s` | `[DOS DESKTOP] Rendered Desktop, Dock, Terminal, And Cursor (PixelVerify=PASS)` | Authenticated Desktop Draw + Software Pixel Verification |

**Derived Aggregate Phases:**
- **Firmware To Kernel Entry:** `1.600s` (`1.479s` OVMF + `0.121s` `BOOTX64.EFI`)
- **Kernel Bring-Up + All 8 Self-Tests:** `1.692s` (`1.600s` -> `3.292s`)
- **Desktop Launch + Splash + Login Prompt:** `2.265s` (Fixed Splash Delay Dominates ~82% Of Phase)
- **Login Submit To Interactive Workspace:** `0.093s`

---

## 3. Binary & Memory Footprint Analysis (Measured)

### 3.1 Artifact Sizes & ELF Section Breakdown (`size`)

| Artifact Path | Disk File Size (Bytes) | `.text` (Bytes) | `.data` (Bytes) | `.bss` (Bytes) | Total `dec` (Bytes) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `Build/BOOTX64.EFI` | `14,459` | — (PE32+) | — | — | — |
| `Build/Kernel.elf` | `352,960` | `117,540` | `72` | `76,368` | `193,980` |
| `Build/Desktop.elf` | `116,568` | `56,042` | `120` | `442,976` | `499,138` |
| `Build/Shell.elf` | `31,024` | `8,529` | `0` | `0` | `8,529` |
| `Build/NetTest.elf` | `22,568` | `4,633` | `0` | `0` | `4,633` |
| `Build/HelloUser.elf` | `21,008` | `3,368` | `0` | `0` | `3,368` |
| `Build/FaultUser.elf` | `20,728` | `3,219` | `0` | `0` | `3,219` |
| `Build/MakeDfsImage` | `16,840` | — (Host ELF) | — | — | — |
| `Build/EfiBoot.img` | `8,388,608` (`8 MiB`) | — | — | — | — |
| `Build/DOSV1.iso` | `9,138,176` (`~8.72 MiB`) | — | — | — | — |
| `Build/TestDisk.img` | `16,777,216` (`16 MiB`) | — | — | — | — |
| `Build/TestDisk.vdi` | `1,049,600` | — | — | — | — |

### 3.2 Subsystem Source Volume Distribution

| Subsystem | Source Files | Lines Of Code | Primary Size Driver |
| :--- | :--- | :--- | :--- |
| `Userland` | `12` | `3,806` | `Desktop.c` (`98,806` Bytes Monolithic GUI/App Suite) |
| `Kernel/Drivers` | `15` | `2,910` | AHCI SATA, E1000/E1000E NIC, PS/2, VMMouse, Framebuffer |
| `Kernel/FileSystem` | `3` | `1,844` | DFS V1 Format, Bitmap/Inode Engine, VFS Dispatch |
| `Kernel/MemoryManagement` | `6` | `1,727` | PMM Bitmap, 4-Level VMM, Kernel Heap + Self-Tests |
| `Kernel/ProcessManagement` | `6` | `1,662` | Scheduler, Syscall Dispatch, User ELF Loader & Runner |
| `Kernel/Include` | `46` | `1,460` | Shared Subsystem Contracts & Type Headers |
| `Kernel/Architecture` | `18` | `1,377` | GDT, TSS, IDT, PIC, Assembly Context & Syscall Stubs |
| `Kernel/Network` | `8` | `1,373` | Ethernet, ARP, IPv4, ICMP, UDP, DNS, Minimal TCP |
| `Boot` | `3` | `906` | Custom PE32+ UEFI Bootloader & HHDM Adapter |
| `Scripts` & `Tools` & `Kernel/Core` | `9` | `1,123` | `KernelMain.c`, `MakeDfsImage.c`, QEMU Validation Scripts |
| **Total Repository Code** | **121** | **18,238** | Zero External Runtime Libraries |

---

## 4. Micro-Benchmark Status & Algorithmic Cost Analysis

**Audit Finding:** The Repository Currently Contains **Zero `RDTSC` Or High-Precision Timer Micro-Benchmarks**. All Sub-Millisecond Metrics Below Reflect Status `Not Yet Instrumented` Alongside Exact Verified Complexity Bounds From Source Inspection.

| Workload Category | Instrumentation Status | Measured Complexity / Hardware Constant Observed In Source | Primary Bottleneck |
| :--- | :--- | :--- | :--- |
| **PMM Frame Alloc / Free** | `Not Yet Instrumented` | Linear Bitmap Word Scan From Cursor On Alloc; Every `pmm_free_frame` Executes `pmm_is_frame_permanently_reserved` `O(R)` Region Loop | Per-Free Reserved-Region Table Scan (`PhysicalMemoryManager.c`) |
| **VMM Map / Unmap / CR3** | `Not Yet Instrumented` | 4-Level Walk Per `4 KiB` Page (`invlpg` Per Mapped/Unmapped Frame; No `2 MiB` Mapping Support) | `4 KiB`-Only Granularity For Linear Framebuffer & User Images (`VirtualMemoryManager.c`) |
| **Kernel Heap (`kmalloc`/`kfree`)** | `Not Yet Instrumented` | Unordered Linked-List First-Fit Walk `O(B)` Over Header List; No Size-Class Bins Or Free List Index | Linear Walk Degradation Under Heap Fragmentation (`KernelHeap.c`) |
| **Context Switch (`Scheduler.c`)** | `Not Yet Instrumented` | Co-Operative `scheduler_yield` Active; Preemptive `scheduler_on_timer_tick` Currently Unwired From `100 Hz` (`10 ms`) PIT ISR | Timer-Driven Preemption Latency Unbounded In Compute Loops |
| **System Call (`SYSCALL`/`SYSRET`)** | `Not Yet Instrumented` | Direct MSR `SYSCALL` Entry (~Tens Of Cycles Hardware + Register Save + Table Dispatch); `SYS_MSLEEP` Busy-Polls At `10 ms` PIT Tick Resolution | Coarse `10 ms` Sleep Granularity; Synchronous Serial Console Logging |
| **AHCI Storage I/O (`AhciStorage.c`)** | `Not Yet Instrumented` | Synchronous Busy-Wait Loop Up To `10,000,000` Iterations Per Command; `8`-Sector (`4 KiB`) Transfer Cap Per DMA Command | Small `4 KiB` Bounce Cap + Synchronous CPU Polling (No IRQ Driven Completion) |
| **DFS V1 File I/O (`DfsFileSystem.c`)** | `Not Yet Instrumented` | Synchronous Sector I/O With Zero Buffer Cache; Max File Size `4,259,840 Bytes` (12 Direct + 1024 Single-Indirect Blocks) | Uncached Metadata/Bitmap Reads & Single-Sector/Small-Extent Flushes |
| **Network (`E1000Net.c`)** | `Not Yet Instrumented` | Polling RX Ring Inside Syscalls / Helpers; TX Wait Loop Up To `2,000,000` Spins; Fixed Gateway Ping Observed At `0 ms` (`<10 ms` PIT Tick) | Polling-Driven RX Drops Under Burst Traffic; No Interrupt-Driven Queue |
| **User Framebuffer Rendering (`Desktop.c`)** | `Not Yet Instrumented` | Mapped Over `SYSCALL` Without `VMM_FLAG_NO_CACHE` (Write-Back Default Instead Of Write-Combining); Software Pixel Loop On Full Windows | Un-Accelerated CPU Fill Over Unoptimized Page Attributes |

---

## 5. Identified Performance Improvement Opportunities (Post-Baseline)

1. **P1 — Unnecessary Boot Latency From Always-On Self-Tests (`1.692s` + Destructive Disk Writes):**
   - Running Heavy PMM/AHCI/DFS/Fault Tests On Every Normal User Boot Adds `~1.7s` And Mutates Disk State. Gating Heavy Tests Behind A Boot Flag Or Kernel Self-Test Mode Cuts Kernel-To-Splash Time Below `~0.5s` (Estimate Pending Instrumentation).
2. **P2 — `4 KiB` AHCI DMA Bounce Transfer Limit (`AhciStorage.c`):**
   - Increasing Multi-Sector PRD Entry Support Above `8` Sectors (`4 KiB`) Reduces Command Submission Overhead For Multi-Ten-KiB ELF Loads (`Desktop.elf` At `116,568 B` Requires ~29 Sequential Synchronized AHCI Commands Today).
3. **P2 — Framebuffer Write-Combining / Caching Attributes (`Framebuffer.c` + `VirtualMemoryManager.c`):**
   - Mapping Physical MMIO Framebuffer Pages With Proper PAT/Write-Combining (`WC`) Or Uncached Semantics Instead Of Cacheable WB Improves Correctness On Real Hardware And High-Rate Software Blitting Throughput.
4. **P2 — Instrument `RDTSC` + PIT Calibration Harness (`Kernel/` Self-Test Telemetry Mode):**
   - Adding A Calibration Harness Will Replace `Not Yet Instrumented` Rows With Reproducible Cycle-Count Distributions (P50 / P95 / Max) For `kmalloc`, `VMM Map`, `SYSCALL` Null Roundtrip, `DFS` Sequential 64 KiB Read/Write, And `E1000` Ping Latency.

---

## 6. Next Actions For Phase 2 Performance Sign-Off

1. Gate Boot Tests So Measured Clean Boot Time And Test-Mode Boot Time Are Tracked Independently.
2. Add A Minimal `RDTSC` + PIT Calibration Module Executed Under `make test-bench` (Non-Default Boot Target).
3. Implement `O(1)` Or Bitset Fast-Path For `pmm_free_frame` Validation And Interrupt-Driven Completion Paths Once Concurrency Locks Are Active (P0/P1 First).
