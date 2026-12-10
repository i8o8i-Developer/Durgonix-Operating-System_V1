# DOS — Durgonix Operating System V1
# GDB Initialization For Remote QEMU Kernel Debugging

set disassembly-flavor intel
set pagination off
file Build/Kernel.elf
target remote localhost:1234
break kernel_entry
break kernel_main
