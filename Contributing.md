# Contributing To DOS V1

## Engineering Principles

1. Follow The Milestone Sequence Strictly. Do Not Introduce Later-Milestone Subsystems Prematurely.
2. Keep All Kernel Code Freestanding With Warnings Treated As Errors (`-Wall -Wextra -Werror`).
3. Validate All Bootloader-Provided Pointers, Counts, And Addresses Before Dereferencing Them.
4. Keep Architecture-Specific Code Inside `Kernel/Architecture/X86_64/`.
5. Never Test Experimental Builds On Physical Host Boot Storage; Always Verify In QEMU First.

## Naming Conventions

| Area | Convention | Example |
|---|---|---|
| Documentation Headings And Prose | Title Case | `Physical Memory Management` |
| Markdown Files | PascalCase | `DevelopmentEnvironment.md` |
| Directories | PascalCase | `Kernel/Core/` |
| C Source And Header Files | PascalCase | `KernelMain.c`, `BootInfo.h` |
| Assembly Files | PascalCase | `Entry.asm` |
| Shell Script Files | PascalCase | `RunQEMU.sh` |
| C Functions And Variables | `snake_case` | `serial_initialize()`, `boot_info` |
| C Structs, Enums, And Typedefs | PascalCase | `BootInformation` |
| Macros And Constants | `UPPER_SNAKE_CASE` | `COM1_PORT` |

External Specifications And Tooling Files (`Makefile`, `.gitignore`, `.gdbinit`, `limine.h`, `limine.conf`, `README.md`) Retain Their Standard Conventional Names.
