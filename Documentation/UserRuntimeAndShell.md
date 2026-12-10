# DOS V1 User-Space C Runtime And Interactive Shell

## Minimal User-Space C Runtime (`Userland/Runtime/`)

All User-Space Programs In **DOS V1** Link Against The Freestanding Ring `3` Runtime Without Host C Libraries:

- **Startup & Exit Contract ([Crt0.asm](../../Userland/Runtime/Crt0.asm)):**
  1. `_start` Aligns `RSP` To A `16`-Byte Boundary As Required By The System V `x86_64` ABI.
  2. Invokes `int64_t user_main(void)` Supplied By The User Program.
  3. Passes `user_main`'s Return Value In `RDI` Directly Into `SYS_EXIT` (`RAX = 3`).
  4. Never Assumes Host Arguments Or Host C Runtime Initializers.
- **Runtime Helpers ([DosUserRuntime.c](../../Userland/Runtime/DosUserRuntime.c), [DosUserRuntime.h](../../Userland/Runtime/Include/DosUserRuntime.h)):**
  - Syscall Wrappers: `dos_abi_version()`, `dos_getpid()`, `dos_write()`, `dos_read()`, `dos_exit()`, `dos_meminfo()`, `dos_reboot()`, `dos_exec()`, `dos_fs_list()`, `dos_fs_read()`.
  - Memory & String Utilities: `user_memset()`, `user_memcpy()`, `user_memzero()`, `user_strlen()`, `user_strcmp()`, `user_strncmp()`, `user_strcpy_bounded()`.
  - Console I/O & Line Editing: `user_putc()`, `user_print()`, `user_print_dec()`, `user_print_hex()`, `user_readline()` (Supports Backspace Editing And `\r`/`\n` Normalization Over `SYS_READ`/`SYS_WRITE`).

## User-Space Interactive Shell (`Userland/Shell/Shell.c` -> `/System/Shell.elf`)

The Interactive Shell Runs Completely In Ring `3` After Kernel Initialization And Reads Commands From Console Input (`COM1` Serial Or PS/2 Keyboard) Using `dos_read()`.

### Built-In Shell Commands

| Command | Input / Arguments | Defined Output Behavior |
|---|---|---|
| `help` | None | Prints All Supported Commands And Usage In Title Case |
| `clear` | None | Sends ANSI Clear Screen (`ESC[2J ESC[H`) And Prints `[DOS SHELL] Screen Cleared` |
| `meminfo` | None | Queries `SYS_MEMINFO` And Displays Physical Frames, Usable MiB, Kernel Heap Usage, And Uptime Ticks |
| `ls [path]` | Optional Directory Path (Defaults To `/`) | Lists Directory Entries Returned By `SYS_FS_LIST` Tagged With `[DIR]` Or `[FILE]` |
| `cat <path>` | File Path On `DFS V1` | Reads File Via `SYS_FS_READ` And Prints Contents Or A Defined Error Message |
| `run <path>` | ELF64 Binary Path On `DFS V1` | Spawns Child Ring `3` Process Via `SYS_EXEC` And Prints Exit Code Or CPU Fault Isolation Status |
| `pid` | None | Displays Current Shell Process ID From `SYS_GETPID` |
| `echo <text>` | Arbitrary Text | Prints Text Arguments Back To Console |
| `reboot` | None | Logs Reboot Intent And Invokes `SYS_REBOOT` |
| `exit` | None | Cleanly Exits Shell With Status `0` Via `SYS_EXIT` |

## Process Nesting And Child Fault Isolation

When The Shell Runs `run <path>` (For Example, `run /System/FaultUser.elf`):

1. `SYS_EXEC` Validates The User Path And Output Status Pointer In The Parent Shell's `AddressSpace`.
2. `user_process_run_from_vfs()` Saves The Parent `ActiveUserProcess` Context, Allocates An Isolated `AddressSpace` (`PML4`) And Kernel Stack (`TSS.RSP0`), Loads The Child ELF64 Image, And Enters Ring `3`.
3. If The Child Raises A CPU Exception (`#PF`, `#UD`, `#GP`), Kernel `exception_dispatch()` Aborts Only The Child Process, Releases Its Physical Frames, Restores The Parent Shell's `AddressSpace` And Kernel Stack, And Returns `terminated_by_fault = 1` To The Shell.
4. The User-Space Shell Remains Unharmed And Continues Accepting Commands.
