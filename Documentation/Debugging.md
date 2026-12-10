# Debugging DOS V1 With QEMU And GDB

## Serial Console Diagnostics

All Early Kernel Output Is Directed To COM1 (`0x3F8`) Configured At `115200` Baud, 8 Data Bits, No Parity, 1 Stop Bit (`8N1`).

In QEMU, `-serial stdio` Connects COM1 Directly To Your Terminal Standard Output, While `-serial file:Build/SerialBoot.log` Captures Deterministic Logs For Automated Smoke Tests.

## Interactive GDB Session

1. Start QEMU Paused With Its Built-In GDB Stub Listening On TCP Port `1234`:

```bash
make debug
```

2. In A Second WSL2 Terminal Inside `DOS/`, Launch `gdb` (Which Automatically Reads `.gdbinit`, Or Pass `-x .gdbinit` Explicitly):

```bash
gdb -x .gdbinit Build/Kernel.elf
```

3. Useful GDB Commands Once Connected:

```gdb
(gdb) break kernel_entry
(gdb) break kernel_main
(gdb) continue
(gdb) info registers
(gdb) backtrace
(gdb) x/10i $rip
```

## Troubleshooting Tips

- **OVMF Firmware Path:** `Scripts/RunQEMU.sh` And `Scripts/DebugQEMU.sh` Search Standard Ubuntu OVMF Locations (`/usr/share/OVMF/OVMF_CODE_4M.fd`, `/usr/share/OVMF/OVMF_CODE.fd`, `/usr/share/ovmf/OVMF.fd`). Override With `OVMF_PATH=/path/to/OVMF_CODE.fd make run` If Needed.
- **GDB Refuses `.gdbinit` Auto-Load:** Add `add-auto-load-safe-path /path/to/DOS/.gdbinit` To `~/.gdbinit`, Or Run `gdb -x .gdbinit Build/Kernel.elf`.
- **Higher-Half Symbols:** `Kernel.elf` Is Linked At `0xffffffff80000000` With Full DWARF Debug Symbols (`-g` For `gcc`, `-g -F dwarf` For `nasm`), So GDB Resolves Function Names And Source Lines Directly Without Address Relocation Offsets.
