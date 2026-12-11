# Development Environment

## Host And Build Environment Boundary

- **Host Operating System:** Microsoft Windows 11 (`Win32NT 10.0.26300.0`)
- **Build And Emulation Environment:** WSL2 (`Ubuntu 24.04.4 LTS`, Kernel `6.6.114.1-microsoft-standard-WSL2 x86_64`)
- **Path Boundary:** Windows Stores The Repository At `C:\Users\i8o8i\OneDrive\Desktop\PROJECT_DOS_V1\DOS`. Inside WSL2, Always Work From `/mnt/c/Users/i8o8i/OneDrive/Desktop/PROJECT_DOS_V1/DOS` (Or Clone Into A Linux Filesystem Path For Faster Disk I/O). Do Not Mix Windows Path Separators Into `Makefile` Or Shell Scripts.

## Inspected Toolchain Inventory

Inspected On `2026-12-10` Inside `Ubuntu-24.04` WSL2:

| Tool | Status | Observed Version / Path | Role |
|---|---|---|---|
| `git` | Installed | `git version 2.43.0` (`/usr/bin/git`) | Version Control |
| `make` | Installed | `GNU Make 4.3` (`/usr/bin/make`) | Build Orchestration |
| `gcc` | Installed | `gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0` (`/usr/bin/gcc`) | Freestanding `x86_64` C Compiler |
| `ld` | Installed | `GNU ld (GNU Binutils for Ubuntu) 2.42` (`/usr/bin/ld`) | ELF64 Kernel Linker |
| `objdump` | Installed | `GNU objdump (GNU Binutils for Ubuntu) 2.42` (`/usr/bin/objdump`) | Disassembler |
| `readelf` | Installed | `GNU readelf (GNU Binutils for Ubuntu) 2.42` (`/usr/bin/readelf`) | ELF Header And Section Inspector |
| `curl` | Optional | `curl 8.5.0` (`/usr/bin/curl`) | Optional Download Utility |
| `nasm` | Installed | `NASM version 2.16.01` | `x86_64` Assembler |
| `qemu-system-x86_64` | Installed | `QEMU emulator version 8.2.2 (Debian 1:8.2.2+ds-0ubuntu1.20)` | `x86_64` Virtual Machine Emulator |
| `qemu-img` | Installed | `qemu-img version 8.2.2` (`qemu-utils`) | Raw-To-VDI Conversion For VirtualBox (`make vdi`) |
| `python3` | Installed | `Python 3.12.3` (`/usr/bin/python3`) | Mock Echo/DNS Harness (`TestShellQEMU.sh`) & Deterministic VDI UUID Writer |
| `sgdisk` | Installed | `GPT fdisk 1.0.10` (`gdisk`) | GPT ESP/DFS Partitioning (`InstallDOS.sh`) |
| `gdb` | Installed | `GNU gdb (Ubuntu 15.1-1ubuntu1~24.04.1) 15.1` | Kernel Debugger |
| `xorriso` | Installed | `xorriso 1.5.6` | Bootable ISO Image Builder |
| `mtools` | Installed | `mtools (GNU mtools) 4.0.43` | FAT Filesystem Utilities |
| `dosfstools` | Installed | `dosfstools` (`mkfs.fat` Installed) | FAT Image Creation (`mkfs.fat`) |
| `ovmf` | Installed | `/usr/share/OVMF/OVMF_CODE_4M.fd` | UEFI Firmware For QEMU |

## Freestanding Compiler Verification

Because Ubuntu's Native `gcc` (`13.3.0`) Targets `x86_64` ELF Directly, It Serves As A Verified Freestanding Compiler When Invoked With Explicit Kernel Flags (`-ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -mcmodel=kernel -fcf-protection=none -m64`). Note That `-fcf-protection=none` Is Required On Ubuntu 24.04 GCC To Suppress Automatic `endbr64` CET Prologue Instructions Until CET Support Is Explicitly Configured.

Verification Test Executed In WSL2:

```bash
echo 'int test_freestanding(void) { return 42; }' > /tmp/dos_test.c
gcc -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -fcf-protection=none -m64 -c /tmp/dos_test.c -o /tmp/dos_test.o
objdump -d /tmp/dos_test.o
```

Observed Disassembly Output:

```text
0000000000000000 <test_freestanding>:
   0:   55                      push   %rbp
   1:   48 89 e5                mov    %rsp,%rbp
   4:   b8 2a 00 00 00          mov    $0x2a,%eax
   9:   5d                      pop    %rbp
   a:   c3                      ret
```

## Installation Command For Missing Dependencies

Run The Following Command Inside Your `Ubuntu-24.04` WSL2 Shell To Install All Missing Milestone 0 And Milestone 1 Tools:

```bash
sudo apt update && sudo apt install -y build-essential nasm qemu-system-x86 qemu-utils python3 gdisk gdb xorriso mtools dosfstools ovmf
```
