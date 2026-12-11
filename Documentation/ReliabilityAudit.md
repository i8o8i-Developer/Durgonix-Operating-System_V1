# DOS V1 Reliability & Concurrency Audit

## 1. Concurrency, Race Conditions & Deadlock Hazards

| Subsystem | Files & Symbols | Synchronization Status | Verified Race / Deadlock Risk |
|---|---|---|---|
| Spinlock Primitive | [`Kernel/Include/Spinlock.h`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Include/Spinlock.h) | Implemented (`__atomic_test_and_set` + `cli`) | Non-Reentrant; Double Acquire On Same CPU Permanently Deadlocks With `IF=0` |
| Memory Management | `PhysicalMemoryManager.c`, `VirtualMemoryManager.c`, `KernelHeap.c` | **No Locking** | Concurrent Thread/IRQ Allocations Or Unmaps Corrupt Bitmap Counts, Page Tables, And Heap Doubly-Linked Lists |
| Thread Scheduler | [`Kernel/ProcessManagement/Scheduler.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/Scheduler.c) | `g_sched_lock` On Queue Ops; `IF=0` On Switch | `scheduler_on_timer_tick()` Unwired (`PitTimer.c:19`); Preemptive Interrupt While In Ring 3 Would Not Switch `CR3`/`TSS.rsp[0]` |
| Storage (`AHCI`) | [`Kernel/Drivers/Storage/AhciStorage.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Drivers/Storage/AhciStorage.c) | **No Locking** | Single `g_primary_port`, Slot `0`, And Shared `dma_bounce_virt`; Unprotected Under Concurrent Threads |
| Filesystem (`VFS` / `DFS`) | [`Vfs.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/FileSystem/Vfs.c), [`DfsFileSystem.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/FileSystem/DfsFileSystem.c) | **No Locking** | Single Global `ctx->scratch_block`, `g_open_files[32]`, And Non-Atomic Bitmap/Inode RMW |
| Networking & Sockets | `E1000Net.c`, `Arp.c`, `Udp.c`, `Tcp.c`, `Socket.c` | **No Locking** | Global Descriptor Rings (`g_rx_cur`, `g_tx_cur`), `g_sockets[16]`, And `g_tcp_conns[8]` Unprotected |
| PS/2 Keyboard & Mouse | [`Ps2Keyboard.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Drivers/Input/Ps2Keyboard.c), [`Ps2Mouse.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Drivers/Input/Ps2Mouse.c) | Partial (`g_keyboard_lock`, `g_ev_lock`) | `keyboard_irq_handler()` Omits `PS2_STAT_AUX_DATA` Check (`0x20`), Risking Stealing Mouse Bytes; Modifier Flags Mutated Unlocked; `ps2_mouse_get_position()` Unlocked |
| Serial & BootConsole | [`Serial.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Drivers/Serial/Serial.c), [`BootConsole.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Drivers/Graphics/BootConsole.c) | **No Locking** | `serial_write_char()` Updates Framebuffer Cursor/Scroll State Without Interrupt Guard; `memcpy` Drops `volatile` On VRAM |
| `SYS_EXEC` / Syscall State | [`UserProcess.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/UserProcess.c), [`Syscall.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/Syscall.c) | **No Locking** | `g_next_exec_pid++` Unprotected; `user_return_to_kernel()` (`UserEntry.asm:112`) Returns With `cli` Active (`IF=0`) |

---

## 2. Memory Allocation & Resource Leak Defects

1. **`E1000Net.c` Frame Leaks On OOM (`L337, 353, 362, 418`):** Allocation Failure During TX Ring Or Buffer Setup Or Registry Insertion Does Not Free Previously Allocated RX/TX Physical Frames.
2. **`AhciStorage.c` Frame & Mapping Leaks (`L353-365, 479-482`):** `vmm_map_page` Failure On Page 1 Fails To Unmap Page 0; `block_device_register()` Failure Leaks `clb_fb_phys`, `cmd_table_phys`, And `dma_bounce_phys`.
3. **`KernelHeap.c` Non-Shrinking Expansion (`L101-149`):** Heap Grows Up To `16 MiB` On Demand, Yet `kfree()` Never Unmaps Empty Trailing Pages Back To VMM/PMM; Fragmentation Or Sustained Churn Permanently Consumes Heap Capacity.
4. **`DfsFileSystem.c` Disk Inode & Block Leaks (`L248-286, 815-823, 873-891`):**
   - `dfs_create_node_op()` Allocates And Persists The New Inode And Updates `free_inode_count` *Before* `dfs_add_directory_entry()` — If Directory Append Fails (`VFS_ERR_NO_SPACE`), The Inode Is Permanently Leaked On Disk.
   - `dfs_add_directory_entry()` Leaks `new_blk` On Write Failure; `dfs_remove_directory_entry()` Never Reclaims Empty Directory Data Blocks.
5. **`Vfs.c` Open Handle Bugs (`L171-225, 367-382`):** `vfs_remove()` Does Not Reject Or Invalidate Open `g_open_files` Handles Referencing A Removed Inode; `vfs_open()` Permits `VFS_OPEN_TRUNCATE` Without `VFS_OPEN_WRITE`.
6. **`Drivers/Bus/Pci.c` Silent Overwrite (`L41-47, 76`):** `pci_config_write_u16()` Uses 32-Bit RMW On `0x04` (Command), Accidentally Writing Back W1C Status Bits; `MAX_PCI_DEVICES = 64` Silently Drops Excess Devices.

---

## 3. Protocol, Storage & Platform Reliability Defects

### Storage & Filesystem Integrity
- **Boot-Time Disk Mutation (`DriversTest.c:73-87`, `FileSystemTest.c:82-166`):** `DriversTest.c` Overwrites **LBA 1..2** Of `ahci0` Every Boot, Which Destroys GPT Headers/Partition Tables When `ahci0` Is A GPT Disk (`DOSBootableDisk.img`). `FileSystemTest.c` Remounts Root `RW` And Modifies `/User/Large.bin` & `/User/Persist.txt` On Every Normal Boot.
- **AHCI 32-Bit/DMA Robustness (`AhciStorage.c:38, 203-239`):** Never Verifies `CAP.S64A` Before Programming 64-Bit Physical Addresses (`clbu`/`dbau`) Nor Checks `cmd_hdr->prdbc` After DMA Completion Nor Recovers From `HBA_PxIS_TFES`; Non-Page-Aligned `BAR5` Offset `> 0xF00` Would Exceed `2`-Page MMIO Map.
- **DFS Superblock Geometry Gaps (`DfsFileSystem.c:452-470`):** Mount Validates `magic`, `version`, `block_size`, `total_blocks`, `root_inode`, And FNV-1a Checksum, Yet Omits Checks For Metadata Region Non-Overlap, `inode_count <= inode_table_block_count * DFS_INODES_PER_BLOCK`, And `signature`.

### Networking State & Data Loss
- **UDP Ring Buffer Overwrite Bug (`Udp.c:155-173`):** On Wrapped Queue Conditions (`head == tail == 0` With Occupied Slots), `next_head` Equals `1 != tail`, Causing The 5th Enqueued Datagram To Overwrite An Unread Datagram In `queue[0]`. Payloads `> 1024 B` Are Silently Truncated.
- **TCP Reliability Gaps (`Tcp.c:110-321`):**
  - No Retransmissions Or Timeout Backoff (`tcp_connect`, `tcp_send`, `tcp_close`). On `tcp_send` Timeout (`2000 ms`), `conn->snd_nxt` Remains Incorrectly Incremented.
  - No `TIME_WAIT` Or `RST`/`SYN|ACK`/`FIN` Sequence Number Validation; 32-Bit Sequence Numbers Compare With Raw `<`/`>` Failing Across Wraparound; Port Allocation Incrementing From `52000U` Never Checks Active Slot Collisions; Advertised Window Hardcoded To `2048` Regardless Of Buffered `rx_len`.
- **E1000 RX Descriptor Errors Ignored (`E1000Net.c:225-247`):** Ignores `desc->errors` And `EOP` (`0x02`) Bit.

### Exception Handling & Panic Diagnostics
- **Working Baseline Verified In QEMU:** `Exceptions.c` (`#UD`, `#PF` CR2 Decoding, Register Dump), `#DF` Dedicated `IST1` (`8 KiB` Stack In `Gdt.c:54`), Ring-3 Fault Isolation (`FaultUser.elf` Terminated Safely With Socket Reclamation), And `Panic.c` Spin-Halt Verified Via `make test`, `make test-exception`, And `make test-pagefault`.
- **Residual Risks Found:** `Exceptions.c:138-141` Routes Any Ring-3 CS `#DF` (Vector 8) Through `user_process_abort_from_fault` Instead Of Halting Unrecoverably; Missing Test Coverage For Real Hardware Double-Fault Recovery And Nested Exceptions While Locks Are Held.
- **CMOS RTC Mismatch Fallthrough (`RtcClock.c:47-74`):** If All 8 UIP Double-Reads Mismatch, `rtc_read_datetime()` Silently Uses The Mismatched Snapshot.

---

## 4. Stress & Concurrent Workload Readiness Assessment

| Audit Requirement | Current Coverage Status | Finding |
|---|---|---|
| Heap Stress & Fragmentation | **Partial** (`KernelHeapTest.c`) | Deterministic Small/Odd/Expand Pass Only; No Randomized Long-Run Stress/Churn Test |
| Concurrent Thread Preemption | **Incomplete** (`SchedulerTest.c`) | Cooperative `scheduler_yield()` Only; Timer Tick Preemption Unwired |
| Filesystem Integrity | **Verified Single-Thread** (`FileSystemTest.c`) | 70 KiB Indirect I/O & Remount Persistence Pass On QEMU `q35`; Unsafe Under Concurrent VFS Access Or Unclean Power Loss (No Journal) |
| Exception & Panic Diagnostics | **Verified** (`test-exception`, `test-pagefault`) | `#UD`, Kernel `#PF` CR2, And Ring-3 `#PF` Containment Verified |
| Cross-Hypervisor Stability | **Partially Verified** | QEMU `q35` + OVMF Passes All Targets; VirtualBox Boot Reached Kernel Console (`1024x768`, `AHCI` Disk, `82540EM` Init Fixed In `c02d419`, Live VirtualBox Desktop Confirmation Pending User Re-Test) |
