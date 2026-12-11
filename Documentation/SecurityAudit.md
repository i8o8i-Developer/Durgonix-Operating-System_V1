# DOS V1 Security Audit

## Risk Summary

| Severity | Count | Primary Categories |
|---|---:|---|
| **CRITICAL** | 4 | Syscall Kernel/User OOB Write, Boot/Kernel/ELF W^X Violation, Bootloader ELF Integer Overflows |
| **HIGH** | 8 | `PT_LOAD` Overlap/Guard Overwrite, `framebuffer_map_for_user` Bounds/Leak, Missing SMEP/SMAP & FPU Scrub, Unbounded `SYS_EXEC` Recursion, Heap Metadata Forgery, Missing `memory_region_count` Check, Unprivileged System/Network Syscalls, Hardcoded Ring-3 Login |
| **MEDIUM** | 8 | Syscall Register/TOCTOU Gaps, Interrupt Stack/Exception Edge Cases (`#DF`/NMI/`SYSRET`), ARP Poisoning, Missing L4 Checksums, Fragmented IPv4 Pass-Through, DNS Label/Spoof Risks, Host `MakeDfsImage.c` Buffer Copy |

---

## Critical Findings (`CRITICAL`)

### SEC-C01: Out-Of-Bounds Kernel Read & Arbitrary User Memory Corruption In `SYS_FS_LIST`
- **Location:** [`Kernel/ProcessManagement/Syscall.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/Syscall.c) (`L328-367`), [`Kernel/FileSystem/DfsFileSystem.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/FileSystem/DfsFileSystem.c) (`L1105-1111`)
- **Mechanism:** `handle_sys_fs_list()` Allocates `kentries` And Validates `user_entries_ptr` For `max_entries` Items. However, `dfs_list_dir_op()` Continues Incrementing `*out_count` Past `max_entries` When A Directory Has Additional Entries. `handle_sys_fs_list()` Then Loops `0 .. entry_count - 1`, Reading Out-Of-Bounds Beyond `kentries` (Kernel Heap Disclosure) And Writing Past The Validated User Buffer Into Unvalidated Addresses.
- **Remediation:** Clamp `*out_count` To `max_entries` Inside `dfs_list_dir_op()` **And** Enforce `if (entry_count > max_entries) return SYSCALL_ERR_IO;` Inside `handle_sys_fs_list()`.

### SEC-C02: Total Absence Of W^X Across Bootloader, HHDM, Kernel, And ELF64 Loader
- **Location:** [`Boot/Uefi/UefiBoot.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Boot/Uefi/UefiBoot.c) (`L257-288, 561-571`), [`Kernel/ProcessManagement/ElfLoader.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/ElfLoader.c) (`L160-166`)
- **Mechanism:**
  - `UefiBoot.c` Maps The Entire Kernel (`[min_vaddr, max_vaddr)`) And All HHDM 2 MiB Pages (Including Kernel Stacks) With `PTE_PRESENT | PTE_WRITABLE` And No `PTE_NO_EXECUTE`, Making Kernel `.text`, `.rodata`, `.data`, And Stacks Writable + Executable.
  - `elf64_load_user_image()` Permits `PF_W | PF_X` Simultaneously Without Rejecting Or Splitting W+X Segments.
- **Remediation:** Map Each Kernel `PT_LOAD` Segment With Per-Segment `PF_W`/`PF_X` Permissions (`Linker.ld` Already Separates `text`, `rodata`, `data`), Apply `PTE_NO_EXECUTE` To HHDM Data/Stacks, And Reject Any `PT_LOAD` Segment Having `(p_flags & (PF_W | PF_X)) == (PF_W | PF_X)`.

### SEC-C03: Bootloader ELF64 Integer Overflows & Out-Of-Bounds Memory Copy
- **Location:** [`Boot/Uefi/UefiBoot.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Boot/Uefi/UefiBoot.c) (`L67-69, 290-309, 395, 421-459`)
- **Mechanism:**
  - `L304`: `hdr->e_phoff + ((uint64_t)hdr->e_phnum * sizeof(Elf64ProgramHeader)) > size` Can Overflow `uint64_t`.
  - `L426`: `p_vaddr + p_memsz` And `align_up_u64()` Lack Overflow Protection.
  - `L453-457`: Neither `p_filesz <= p_memsz` Nor `p_offset + p_filesz <= elf_size` Is Checked, Enabling Physical Out-Of-Bounds Reads/Writes During Boot.
  - `e_entry` Is Not Verified To Lie Inside An Executable `PT_LOAD` Segment Before `jmp r9` (`BootJump.asm:24`).
- **Remediation:** Apply Overflow-Safe Subtraction Checks Matching `Kernel/ProcessManagement/ElfLoader.c:147-158` And Validate `e_entry` Against Executable `PT_LOAD` Bounds.

---

## High-Severity Findings (`HIGH`)

### SEC-H01: Overlapping `PT_LOAD` Segments & Stack Guard Overwrite In `ElfLoader.c`
- **Location:** [`Kernel/ProcessManagement/ElfLoader.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/ElfLoader.c) (`L142-208`), [`Kernel/ProcessManagement/UserProcess.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/UserProcess.c) (`L114-126`)
- **Mechanism:** Existing Mapped Pages In `elf64_load_user_image()` (`L176-194`) Reuse The Earlier Frame And Permissions Without Rejecting Overlap, Letting A Subsequent Writable `PT_LOAD` Overwrite Code Pages Or Bypass NX. Furthermore, Segments May Map Over The Intended Stack Guard Page (`0x00007FFFFFFF9000`) Or `USER_FRAMEBUFFER_VIRTUAL_BASE`.
- **Remediation:** Reject Any Overlapping `PT_LOAD` Page (`vmm_translate() == true` -> Abort Load) And Reserve `[0x00007FFFFFFF0000, USER_SPACE_MAX_ADDR)` From `PT_LOAD` Mappings. Verify `e_entry` Falls Inside A `PF_X` Segment.

### SEC-H02: `framebuffer_map_for_user()` Missing Upper-Bound Check, Caching Flag & Atomic Cleanup
- **Location:** [`Kernel/Drivers/Graphics/Framebuffer.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Drivers/Graphics/Framebuffer.c) (`L47, 102-127`)
- **Mechanism:** Validates `user_vaddr >= 0x0000100000000000ULL`, But Omits `USER_SPACE_MAX_ADDR` Upper Bound And Overflow Checks On `size_bytes` / `aligned_bytes`. Checking Only `vmm_translate()` On Page 0 (`L112-114`) Returns `true` Even If Subsequent Pages Failed Or Were Mapped Differently. Leaves Partial Pages Mapped On Failure And Omits `VMM_FLAG_NO_CACHE`.
- **Remediation:** Validate `user_vaddr + aligned_bytes <= USER_SPACE_MAX_ADDR`, Use Safe Overflow Checks, Track Mapped Framebuffer State Cleanly Or Check Every Page, Roll Back On Partial Error, And Add `VMM_FLAG_NO_CACHE`.

### SEC-H03: Absence Of `SMEP`, `SMAP`, And `FPU`/`SSE` Scrubbing Across Privilege Transitions
- **Location:** [`Cpuid.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Architecture/X86_64/CPU/Cpuid.c) (`L112-113`), [`UserEntry.asm`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Architecture/X86_64/CPU/UserEntry.asm), [`ContextSwitch.asm`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Architecture/X86_64/CPU/ContextSwitch.asm)
- **Mechanism:** `CR4.SMEP` And `CR4.SMAP` Are Detected Yet Never Enabled, Allowing Kernel Code Execution From User Pages (`SMEP=0`) And Requiring Direct Ring-0 Reads/Writes Of User Pointers Throughout `Syscall.c` (`SMAP=0`). Hardware `XMM`/`x87`/`MXCSR` Registers Are Never Cleared Or Saved Between Processes.
- **Remediation:** Enable `CR4.SMEP`, Introduce Explicit `copy_from_user` / `copy_to_user` Routines (Pairing With `CR4.SMAP` + `STAC`/`CLAC`), And Scrub/FXSAVE State On `user_mode_enter` / Process Exit.

### SEC-H04: Kernel Stack Exhaustion Via Unbounded Nested `SYS_EXEC`
- **Location:** [`Kernel/ProcessManagement/UserProcess.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/UserProcess.c) (`L97, 141-169`), [`Syscall.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/Syscall.c) (`L283`)
- **Mechanism:** Each Nested `SYS_EXEC` Places `ActiveUserProcess proc` (>512 Bytes) + `UserProcessResult` On The Parent's `16 KiB` Kernel Heap Stack While Executing The Child Synchronously. Repeated Self-Exec Calls Overflow The Un-Guarded `kmalloc` Kernel Stack Into Adjacent Kernel Heap Metadata.
- **Remediation:** Enforce A Maximum Execution Nesting Depth (e.g., `MAX_EXEC_DEPTH = 4U`) Or Replace Synchronous Nested `SYS_EXEC` With Asynchronous Process Scheduling + `SYS_WAIT`.

### SEC-H05: `KernelHeap` Metadata Pointer Forgery & Unchecked `prev`/`next` Dereference
- **Location:** [`Kernel/MemoryManagement/KernelHeap.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/MemoryManagement/KernelHeap.c) (`L151-174`)
- **Mechanism:** `validate_allocated_pointer()` Only Checks `block->magic == HEAP_BLOCK_MAGIC` And Consistency With Non-Null Neighbors (`block->prev->next == block`). A Crafted `HeapBlockHeader` Inside An Allocated Payload With `prev = NULL, next = NULL` Passes Validation; Corrupted `prev`/`next` Pointers Dereference Unmapped Memory At Ring 0.
- **Remediation:** Enforce `(block->prev == NULL) == (block == g_heap_head)`, Verify Neighbor Addresses Fall Within `[g_heap_start, g_heap_end)`, And Bound-Check `payload_size` Against `g_heap_end`.

### SEC-H06: Unchecked `boot_info->memory_region_count` Array Bounds
- **Location:** [`DosBootAdapter.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Architecture/X86_64/Boot/DosBootAdapter.c) (`L11-28`), [`PhysicalMemoryManager.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/MemoryManagement/PhysicalMemoryManager.c) (`L64-402`)
- **Mechanism:** Every Memory Map Loop Indexes `boot_info->memory_regions[i]` Up To `boot_info->memory_region_count` Without Checking `<= MAX_BOOT_MEMORY_REGIONS` (`128U`).
- **Remediation:** Reject Or Clamp `memory_region_count > MAX_BOOT_MEMORY_REGIONS` Inside `dos_boot_adapter_start()` Before Entering `kernel_main()`.

### SEC-H07: Missing Privilege / Capability Separation On Critical System & Device Syscalls
- **Location:** [`Syscall.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/ProcessManagement/Syscall.c) (`L230-260, 641-664, 753-756`)
- **Mechanism:** Every Ring-3 Process Holds Identical Unauthenticated Capabilities: Any Binary Can Invoke `SYS_REBOOT`, `SYS_POWEROFF`, `SYS_NET_SET_DNS` (Redirecting All System DNS), Or `SYS_GFX_MAP` (Arbitrary Physical Framebuffer R/W Scraping/Spoofing).
- **Remediation:** Introduce Process Privilege Flags / Kernel UID Or Capability Bitmasks In `ActiveUserProcess` (`CAP_SYS_POWER`, `CAP_SYS_NET_ADMIN`, `CAP_SYS_FB`).

### SEC-H08: Client-Only Hardcoded Password Authentication (`Desktop.c` & Unauthenticated `Shell.elf`)
- **Location:** [`Userland/Desktop/Desktop.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Userland/Desktop/Desktop.c) (`L1836, 1866, 1936-1961`), [`Userland/Shell/Shell.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Userland/Shell/Shell.c)
- **Mechanism:** Password `"dos"` Is Hardcoded In Plaintext, Printed On The Login Screen, Checked Exclusively In Ring 3 With No Zeroization Of `password[32]`, Rate Limiting, Or Kernel Session Enforcement (`Shell.elf` Runs Unauthenticated When `Desktop.elf` Exits).
- **Remediation:** Move User Account Storage (Salted Hash) And Session Tokens To Kernel Space (`SYS_AUTH`), Zeroize Sensitive Stack Buffers (`user_memzero`), And Require Authentication Before Spawning `Shell.elf`.

---

## Medium-Severity Findings (`MEDIUM`)

1. **Non-Canonical/Unvalidated `user_rsp` & NMI/`#MC` Without IST (`UserEntry.asm:23-70`, `Idt.c:50-53`):** `SYS_EXIT`/`SYS_DISPATCH` Properly Guards Non-Canonical `RCX` (`Syscall.c:692-694`), Avoiding `SYSRET` Ring-0 `#GP` With User `RSP`, Yet `syscall_entry` Runs 2 Instructions With User `RSP` (NMI/`#MC` Have `IST=0`), And `Exceptions.c:138-141` Misroutes Ring-3-Triggered `#DF` Into `user_process_abort_from_fault` Instead Of Halting.
2. **Syscall TOCTOU & Register Truncation (`Syscall.c:98-122, 274-298, 513-542, 566-582`):** User Buffers Validated Before Blocking Network I/O Or Child Process Execution And Written Directly Afterward; `uint64_t` Syscall Arguments Silently Cast To `uint32_t` (`SYS_NET_SOCKET`, `SYS_NET_PING`, `SYS_NET_SET_DNS`, `size_bytes`).
3. **`vmm_protect_page()` Intermediate `PTE_USER` Desync (`VirtualMemoryManager.c:329-339`):** Modifying `VMM_FLAG_USER` Leaves Intermediate PML4/PDPT/PD `PTE_USER` Bits Stale; `vmm_map_page` Fails To Roll Back Intermediate `PTE_USER` Mutations On OOM.
4. **Unauthenticated ARP Cache Poisoning (`Arp.c:87`):** `arp_handle_packet()` Unconditionally Calls `arp_insert(sender_ip, pkt->sha)` On Any Received ARP Packet.
5. **Missing L4 Checksum Validation & IPv4 Fragmentation Pass-Through (`Ipv4.c:129-167`, `Udp.c:135-174`, `Tcp.c:110-186`):** ICMP, UDP, And TCP Drop Checks On Incoming Checksums, And IPv4 Never Checks `flags_frag_be` For Fragmented Packets.
6. **DNS Spoofing & Malformed Label Bits (`Dns.c:52-64, 80-81, 111, 148-153`):** Ignores UDP Responder IP/Port On `udp_recv()`, Accepts Sequential `tx_id`, Skips Compression Pointers Without Verification, And Accepts Non-Standard Length Bits `0x40..0xBF`.
7. **`DfsFileSystem.c` Unchecked Physical Data Block Bounds (`DfsFileSystem.c:248-286`):** Block Pointers Read From On-Disk Inodes/Indirect Blocks Are Not Validated Against `>= sb.data_start_block` And `< sb.total_blocks`.
8. **Host Tool Filename Overflow (`Tools/MakeDfsImage.c:76-77`):** Copies `strlen(name)` Into Fixed `56`-Byte `DfsDirEntry::name` Without Checking `<= DFS_MAX_NAME_LEN` (`55`).
