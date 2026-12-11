# DOS V1 Architecture Audit

## 1. Bootloader-To-Kernel Control & Memory Architecture

### Handoff Chain
1. **UEFI Firmware (`OVMF` / Q35 or VirtualBox x64 EFI)** Loads [`Boot/Uefi/BOOTX64.EFI`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Boot/Uefi/UefiBoot.c).
2. **`efi_main()` ([`UefiBoot.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Boot/Uefi/UefiBoot.c)):**
   - Locates `\boot\Kernel.elf` (Fallback `\boot\Kernel.bak`), Allocates `64` Page-Table Pages (`256 KiB` Static Pool `PT_POOL_PAGES`), Builds Identity `[0, max_phys)`, HHDM `[0xFFFF800000000000, +max_phys)`, And Higher-Half Kernel Map (`0xFFFFFFFF80000000+`).
   - Exits Boot Services (`5`-Attempt Retry Loop) And Calls `dos_uefi_jump_to_kernel()` ([`BootJump.asm`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Boot/Uefi/BootJump.asm)).
3. **`dos_uefi_jump_to_kernel()` -> `kernel_entry()` ([`Entry.asm`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Architecture/X86_64/Boot/Entry.asm)):**
   - Loads New `CR3`, Sets Higher-Half Kernel Stack (`4` Pages = `16 KiB`), Calls `dos_boot_adapter_start(BootInformation *handoff)`.
4. **`dos_boot_adapter_start()` ([`DosBootAdapter.c`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Architecture/X86_64/Boot/DosBootAdapter.c)):**
   - Validates `magic` (`0x444F53424F4F5431`), `version` (`1`), And `struct_size`, Copies `BootInformation` Into `g_kernel_boot_info`, Zeroes PML4 Lower Half `[0..255]`, Reloads `CR3`, And Enters `kernel_main()`.

### Architectural Findings At Boot Boundary
- **HHDM Region Cap Desync (`UefiBoot.c:539, 608-625`):** Identity/HHDM Page Tables Cap `max_phys` At `MAX_HHDM_GIB` (`16 GiB`), Yet Memory Map Descriptors Above `16 GiB` Are Still Copied Into `BootInformation::memory_regions[]`, Permitting `PMM`/`VMM` To Reference Unmapped Physical RAM.
- **Unmapped Upper-Bound Handoff Risk (`UefiBoot.c:529-546`):** If UEFI Allocates Bootloader, Stack, Or Handoff Pages Above `max_phys`, Writing `CR3` Faults Immediately.
- **Missing `memory_region_count` Validation (`DosBootAdapter.c:11-28`):** Neither `DosBootAdapter.c` Nor `PhysicalMemoryManager.c` Checks `boot_info->memory_region_count <= MAX_BOOT_MEMORY_REGIONS` (`128U`).

---

## 2. Kernel Module Dependency Graph & Initialization Sequence

```text
Boot (UefiBoot -> BootJump -> Entry.asm -> DosBootAdapter)
  └── KernelMain.c
        ├── Early I/O: Serial.c <-> BootConsole.c
        ├── CPU Core : Gdt.c -> Pic.c -> Idt.c <-> Exceptions.c -> Cpuid.c
        ├── Memory   : PhysicalMemoryManager.c -> VirtualMemoryManager.c -> KernelHeap.c
        ├── Sched    : PitTimer.c -> Scheduler.c (ContextSwitch.asm)
        ├── Bus/Dev  : DeviceDriver.c -> Framebuffer.c / InputEvent.c / Ps2Keyboard / Ps2Mouse / Pci.c
        ├── Block/FS : BlockDevice.c -> AhciStorage.c -> Vfs.c -> DfsFileSystem.c
        ├── Net      : NetDevice.c -> E1000Net.c -> Ethernet -> Arp -> Ipv4 -> Udp/Tcp -> Dns/Socket
        └── User/ABI : Syscall.c <-> UserEntry.asm -> ElfLoader.c -> UserProcess.c
```

### Key Architectural Decoupling & Layering Violations
1. **Mutual / Inverted Coupling (`Kernel/Drivers/Serial/Serial.c:135`, `Exceptions.c:138`):**
   - `Serial.c` Calls `boot_console_write_char()` Inside Every `serial_write_char()`, Coupling Low-Level UART Output To Framebuffer Graphics Rendering Without A Lock.
   - `Exceptions.c` Directly Imports `UserProcess.h` To Abort User Mode (`user_process_abort_from_fault()`).
2. **`Shell` / `Desktop` Duplicated UAPI Headers:**
   - Syscall IDs, Error Codes, And ABI Structs Are Duplicated Across [`Kernel/Include/Syscall.h`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Include/Syscall.h), [`Kernel/Include/InputEvent.h`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Include/InputEvent.h), And [`Userland/Runtime/Include/DosUserRuntime.h`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Userland/Runtime/Include/DosUserRuntime.h) Instead Of A Single Shared UAPI Header. Constant Macro Names Diverge (`DOS_PROCESS_OUTPUT_CAP` In `UserProcess.h:10` vs `DOS_PROCESS_OUTPUT_MAX` In `Syscall.h:53`; `VFS_MAX_NAME_LEN 55U` vs `DOS_USER_NAME_MAX 56U`).

---

## 3. Core Architectural Gaps (Stabilization Candidates)

1. **Scheduler / Process Model Split (`Scheduler.c` vs `UserProcess.c`):**
   - `Scheduler.c` Manages Kernel Threads (`KernelThread`) Sharing The Kernel Address Space And Contains `KernelProcess` Struct Definitions, Yet `UserProcess.c` Executes ELF64 Programs Synchronously Outside The Scheduler Via `user_mode_enter()` -> `user_return_to_kernel()`.
   - Calling `SYS_EXEC` Blocks The Parent User Process On Its Kernel Stack (`16 KiB`) With No Recursion Limit, Freezing GUI Rendering In `Desktop.elf` Until Child Exit.
   - **`scheduler_on_timer_tick()` (`Scheduler.c:167`) Is Unwired:** `timer_set_tick_callback()` (`PitTimer.c:85`) Is Never Called, Leaving Preemptive Time-Slicing Inactive (`SchedulerTest.c` Passes Via Cooperative `scheduler_yield()`).
2. **Global Uniprocessor Assumptions:**
   - Single Static GDT/TSS (`Gdt.c:21`), Global `g_syscall_kernel_rsp` / `g_syscall_user_rsp` (`UserEntry.asm:12-13`), And `g_active_process` (`UserProcess.c:23`) Assume Strictly Uniprocessor, Non-Reentrant Execution Without `swapgs` Or Per-CPU State.
3. **VMM Huge-Page & Unmap Policy Asymmetry (`VirtualMemoryManager.c`):**
   - `vmm_translate()` Supports 1 GiB / 2 MiB Huge Pages (`L363-388`), While `vmm_map_page()`, `vmm_unmap_page()`, And `vmm_protect_page()` Only Handle 4 KiB Leaves.
   - Empty Intermediate Page Tables Created By `vmm_map_page()` Are Never Reclaimed By `vmm_unmap_page()` Until `vmm_destroy_address_space()`.
   - `vmm_create_address_space()` Copies Kernel PML4 Entries `[256..511]` At Process Creation Time; Subsequent Higher-Half Top-Level Mappings Would Desynchronize Across Live Address Spaces.
4. **Unlocked Subsystems Despite [`Spinlock.h`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Kernel/Include/Spinlock.h):**
   - Atomic Spinlocks (`__atomic_test_and_set`) Are Implemented In `Spinlock.h` And Used By `Scheduler.c`, `Ps2Keyboard.c`, And `InputEvent.c`, Yet Omitted From `PhysicalMemoryManager.c`, `VirtualMemoryManager.c`, `KernelHeap.c`, `Vfs.c`, `DfsFileSystem.c`, `Socket.c`, `AhciStorage.c`, And `E1000Net.c`.

---

## 4. Naming Convention & Structural Compliance Audit

Assessed Against [`Contributing.md`](file:///c:/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS/Contributing.md) Rules (Title Case Docs/Comments, PascalCase Files/Directories/Types, `snake_case` Functions/Variables, `UPPER_SNAKE_CASE` Constants).

| Scope | Compliance | Verified Deviations |
|---|---|---|
| Filenames & Directories | **Compliant** (With Minor Pair Mismatches) | PascalCase Used Consistently; Interface Header Pairing Differs At `PitTimer.c`/`Timer.h` And `Ps2Keyboard.c`/`Keyboard.h` |
| C Functions & Locals | **Mostly Compliant** | `Boot/Uefi/UefiBoot.c:348-351` Uses `camelCase` (`gLoadedImage`, `gSimpleFs`, `gFileInfo`, `gGop`); `Userland/Desktop/Desktop.c` Uses Unprefixed Helpers (`str_append`, `u64_to_dec`) Alongside `user_*` |
| Types & Enum Constants | **Mostly Compliant** | `FileSystemDriver` (`Vfs.h:58`) Omits `Vfs` Prefix; `UefiSpec.h` Uses UEFI PascalCase Constants (`Efi*`, `Pixel*`) |
| Macros & Constants | **Minor Drift** | Mixed-Case Register Macros (`HBA_PxCMD_*`, `HBA_PxIS_TFES` In `AhciStorage.c:24-28`); Unprefixed Caps (`MAX_PCI_DEVICES`, `TIMER_FREQUENCY_HZ`, `COM1_BASE_PORT`) |
| Comments & Serial Logs | **Minor Drift** | ALL-CAPS Banners (`Panic.c:17`, `Exceptions.c:99`, `KernelMain.c:63-65`); Lowercase Identifier Strings In `KernelHeapTest.c` And `DosBootAdapter.c:41` |
| Monolithic UI File | **Maintainability Concern** | `Userland/Desktop/Desktop.c` Has Grown To `98,806` Bytes (~2,379 Lines), Mixing Compositor, Terminal Emulator, System Monitor, File Explorer, Network Center, Login, And Animation |
