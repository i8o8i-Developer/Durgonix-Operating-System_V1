# ADR 0013: Custom PE32+ UEFI Bootloader & DOS Boot Protocol V1

- **Status:** Accepted
- **Milestone:** Milestone 13 — Custom Bootloader And Installation

## Context

Milestones 1 Through 12 Used Limine (`v9.x-binary`) Strictly As A Temporary Stage-A Bootloader. Milestone 13 Requires Owning The Entire Boot Pipeline From Power-On UEFI Entry To Kernel Handoff Without External Third-Party Bootloaders, Parsing The UEFI Memory Map Directly, Providing Recoverable Boot Failure Diagnostics, And Delivering A Safe Disk Installation Workflow.

## Decision

1. **Zero-SDK PE32+ UEFI Application Built With Host Toolchain (`gcc -mabi=ms` + `ld -m i386pep`):**
   - Compile `Boot/Uefi/UefiBoot.c` With `-mabi=ms -fshort-wchar -fpic -fno-jump-tables` And Assemble `Boot/Uefi/BootJump.asm` With `nasm -f elf64`, Linking Directly Into A Relocatable PC-Relative PE32+ EFI Executable (`--subsystem=10`).
   - Eliminates Any Dependency On `limine`, `gnu-efi`, Or External Windows Cross-Compilers.
2. **Versioned `DOS Boot Protocol V1` (`DOS_BOOT_INFO_MAGIC`, `version = 1`):**
   - Embed Fixed-Length Protocol/Bootloader Identity Arrays Directly Inside `BootInformation` (Replacing External String Pointers) So All Handoff Data Lives Contiguously In One Self-Contained Structure Validated By `DosBootAdapter.c`.
3. **Kernel Recovery Fallback & Safe Installer Guardrails:**
   - Include `\boot\Kernel.bak` Automatic Fallback Inside `BOOTX64.EFI` Plus Clean Return To UEFI Firmware On Unrecoverable Media Errors.
   - Require Explicit Confirmation In `Scripts/InstallDOS.sh` Before Any Disk Write.

## Consequences

- **DOS V1** Has Zero External Bootloader Source Or Binary Dependencies.
- All Memory Map Entries, HHDM Offset, Kernel Segments, And GOP Framebuffer Geometry Flow Directly From OVMF UEFI Through `BootInformation` To `kernel_main()`.
