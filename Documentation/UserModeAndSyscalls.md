# DOS V1 User Mode, System Call ABI, And ELF64 Execution

## User / Kernel Boundary (`x86_64`)

**DOS V1** Enforces Hardware Privilege Separation Between Ring `0` (Kernel Mode) And Ring `3` (User Mode):

- **Virtual Address Split:**
  - User Address Space: `0x0000000000001000` – `0x00007FFFFFFFFFFF` (`VMM_FLAG_USER` Required On All Levels)
  - Kernel & HHDM Space: `0xFFFF800000000000` – `0xFFFFFFFFFFFFFFFF` (Supervisor-Only; Any Ring `3` Access Triggers `#PF` With `USER` Error Bit)
- **Descriptor State:**
  - User Code Selector: `0x23` (`GDT_USER_CODE_SELECTOR | 3`)
  - User Data Selector: `0x1B` (`GDT_USER_DATA_SELECTOR | 3`)
  - Kernel Stack On Hardware Interrupt/Exception: `TSS.RSP0` Updated Via `gdt_set_kernel_stack()` Before Entering User Mode

## Versioned System Call ABI (Version `1`)

System Calls Use The `x86_64` `SYSCALL`/`SYSRET` Instructions Configured Through `IA32_EFER.SCE`, `IA32_STAR`, `IA32_LSTAR`, And `IA32_FMASK`:

| Register | Role |
|---|---|
| `RAX` | Syscall Number (Input) / Return Value Or Negative Error Code (Output) |
| `RDI` | Argument `0` |
| `RSI` | Argument `1` |
| `RDX` | Argument `2` |
| `R10` | Argument `3` |
| `R8` | Argument `4` |
| `R9` | Argument `5` |
| `RCX`, `R11` | Clobbered By `SYSCALL` (Saved User `RIP` And `RFLAGS`) |

### Syscall Table (`DOS_SYSCALL_ABI_VERSION = 1`)

| Number | Name | Signature | Behavior |
|---|---|---|---|
| `0` | `SYS_ABI_VERSION` | `uint64_t sys_abi_version(void)` | Returns `1` |
| `1` | `SYS_GETPID` | `uint64_t sys_getpid(void)` | Returns Active User Process ID |
| `2` | `SYS_WRITE` | `int64_t sys_write(uint64_t fd, const void *buf, uint64_t len)` | Validates User Buffer Pages And Writes To Serial Console (`fd = 1` Or `2`) |
| `3` | `SYS_EXIT` | `void sys_exit(int64_t status)` | Exits User Process Cleanly And Returns Control To Parent Process Or Kernel |
| `4` | `SYS_READ` | `int64_t sys_read(uint64_t fd, void *buf, uint64_t len)` | Reads Available Bytes From Console Input (`fd = 0`: PS/2 Keyboard Or COM1 RX) |
| `5` | `SYS_MEMINFO` | `int64_t sys_meminfo(DosMemInfo *info)` | Writes Physical Memory, Kernel Heap, And Uptime Metrics To Validated User Struct |
| `6` | `SYS_REBOOT` | `void sys_reboot(void)` | Performs Clean Hardware Reset Via `q35` Reset Control (`0xCF9`), `8042`, Or Triple-Fault |
| `7` | `SYS_EXEC` | `int64_t sys_exec(const char *path, DosProcessStatus *status)` | Executes A Child ELF64 Binary From `DFS V1` In An Isolated Address Space And Returns Exit/Fault Status |
| `8` | `SYS_FS_LIST` | `int64_t sys_fs_list(const char *path, DosDirEntry *entries, uint64_t max_entries)` | Lists `DFS V1` Directory Entries Into Validated User Buffer |
| `9` | `SYS_FS_READ` | `int64_t sys_fs_read(const char *path, void *buf, uint64_t max_bytes)` | Reads File Contents From `DFS V1` Into Validated User Buffer |
| `10` | `SYS_NET_INFO` | `int64_t sys_net_info(DosNetInfo *info)` | Reads Active `NetDevice` Status, MAC, IPv4, And Packet Counters |
| `11` | `SYS_NET_SOCKET` | `int64_t sys_net_socket(uint32_t type)` | Opens A `DOS_SOCK_DGRAM` (UDP) Or `DOS_SOCK_STREAM` (TCP) Socket Handle |
| `12` | `SYS_NET_CONNECT` | `int64_t sys_net_connect(int64_t fd, const DosNetEndpoint *ep)` | Associates UDP Peer Or Completes TCP 3-Way Handshake |
| `13` | `SYS_NET_SEND` | `int64_t sys_net_send(int64_t fd, const void *buf, size_t len, const DosNetEndpoint *ep)` | Sends Validated User Buffer Over UDP Or TCP Socket |
| `14` | `SYS_NET_RECV` | `int64_t sys_net_recv(int64_t fd, void *buf, size_t max_len, DosNetEndpoint *src)` | Receives Payload Into Validated User Buffer With Timeout |
| `15` | `SYS_NET_CLOSE` | `int64_t sys_net_close(int64_t fd)` | Sends TCP FIN (If Connected) And Releases Socket Handle |
| `16` | `SYS_NET_RESOLVE` | `int64_t sys_net_resolve(const char *host, uint32_t *out_ip)` | Resolves Hostname Via DNS-Over-UDP (`A` Record) |
| `17` | `SYS_NET_PING` | `int64_t sys_net_ping(uint32_t target_ip, uint32_t *out_rtt_ms)` | Sends ARP + ICMP Echo Request And Measures Round-Trip Time |
| `18` | `SYS_NET_SET_DNS` | `int64_t sys_net_set_dns(uint32_t dns_ip, uint16_t dns_port)` | Overrides Configured DNS Server Endpoint |
| `19` | `SYS_RTC_TIME` | `int64_t sys_rtc_time(DosRtcTime *out_time)` | Reads Current UTC Date/Time From `MC146818` CMOS RTC |
| `20` | `SYS_GFX_INFO` | `int64_t sys_gfx_info(DosFramebufferInfo *info)` | Reads Linear Framebuffer Geometry And Pixel Shifts |
| `21` | `SYS_GFX_MAP` | `int64_t sys_gfx_map(DosFramebufferInfo *info)` | Maps `32`-BPP Framebuffer Pages Into User Space (`0x0000400000000000`) |
| `22` | `SYS_INPUT_POLL` | `int64_t sys_input_poll(DosInputEvent *ev, uint64_t timeout_ms)` | Pops Next Unified Keyboard Or Mouse Event (`1`=Event, `0`=Timeout) |

## User Pointer Validation Rules

Before Reading Or Writing Any User Buffer Inside A System Call, `syscall_validate_user_buffer()` Verifies:

1. No Integer Overflow On `user_ptr + length`.
2. Entire Range Falls Strictly Inside Lower-Half User Space (`0x1000 .. 0x00007FFFFFFFFFFF`).
3. Every `4 KiB` Page In The Span Translates Through The Active `AddressSpace` With `PTE_PRESENT`, `PTE_USER`, And (If Writing) `PTE_WRITABLE`.

## ELF64 Loader And Fault Containment

The ELF64 Loader (`Kernel/ProcessManagement/ElfLoader.c`) Validates `ET_EXEC` `EM_X86_64` Headers, Bounds-Checks Segment Offsets, Maps `PT_LOAD` Segments Into An Isolated `AddressSpace` With `VMM_FLAG_USER` (`W^X` Permissions), And Sets Up A `16 KiB` User Stack With An Unmapped Guard Page. Any Unhandled CPU Exception Raised In Ring `3` (`(frame->cs & 3) == 3`) Terminates Only The Faulting User Process And Safely Restores Kernel Execution.
