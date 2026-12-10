# DOS — Durgonix Operating System V1
# Freestanding x86_64 Kernel And Bootable ISO Build System

SHELL := /bin/bash

CC      := gcc
AS      := nasm
LD      := ld
OBJDUMP := objdump
READELF := readelf
XORRISO := xorriso

BUILD_DIR   := Build
OBJ_DIR     := $(BUILD_DIR)/Obj
ISO_ROOT    := $(BUILD_DIR)/IsoRoot
LIMINE_DIR  := $(BUILD_DIR)/Limine
LIMINE_CLI  := $(LIMINE_DIR)/limine

KERNEL_ELF    := $(BUILD_DIR)/Kernel.elf
ISO_IMAGE     := $(BUILD_DIR)/DOSV1.iso
TEST_DISK     := $(BUILD_DIR)/TestDisk.img
MAKE_DFS_TOOL := $(BUILD_DIR)/MakeDfsImage
USER_HELLO_ELF := $(BUILD_DIR)/HelloUser.elf
USER_FAULT_ELF := $(BUILD_DIR)/FaultUser.elf
USER_NET_ELF   := $(BUILD_DIR)/NetTest.elf
USER_SHELL_ELF := $(BUILD_DIR)/Shell.elf
USER_DESKTOP_ELF := $(BUILD_DIR)/Desktop.elf
LINKER_LD     := Kernel/Linker.ld
USER_LINKER_LD := Userland/UserLinker.ld

C_SOURCES := \
	Kernel/Architecture/X86_64/Boot/LimineAdapter.c \
	Kernel/Architecture/X86_64/CPU/Cpuid.c \
	Kernel/Architecture/X86_64/CPU/Gdt.c \
	Kernel/Architecture/X86_64/Interrupts/Exceptions.c \
	Kernel/Architecture/X86_64/Interrupts/Idt.c \
	Kernel/Architecture/X86_64/Interrupts/Pic.c \
	Kernel/Core/FreestandingRuntime.c \
	Kernel/Core/KernelMain.c \
	Kernel/Core/Panic.c \
	Kernel/Drivers/Bus/Pci.c \
	Kernel/Drivers/DeviceDriver.c \
	Kernel/Drivers/DriversTest.c \
	Kernel/Drivers/Graphics/Framebuffer.c \
	Kernel/Drivers/Input/InputEvent.c \
	Kernel/Drivers/Input/Ps2Keyboard.c \
	Kernel/Drivers/Input/Ps2Mouse.c \
	Kernel/Drivers/Network/E1000Net.c \
	Kernel/Drivers/Network/NetDevice.c \
	Kernel/Drivers/Serial/Serial.c \
	Kernel/Drivers/Storage/AhciStorage.c \
	Kernel/Drivers/Storage/BlockDevice.c \
	Kernel/Drivers/Timer/PitTimer.c \
	Kernel/Drivers/Timer/RtcClock.c \
	Kernel/FileSystem/DfsFileSystem.c \
	Kernel/FileSystem/FileSystemTest.c \
	Kernel/FileSystem/Vfs.c \
	Kernel/MemoryManagement/KernelHeap.c \
	Kernel/MemoryManagement/KernelHeapTest.c \
	Kernel/MemoryManagement/PhysicalMemoryManager.c \
	Kernel/MemoryManagement/PhysicalMemoryTest.c \
	Kernel/MemoryManagement/VirtualMemoryManager.c \
	Kernel/MemoryManagement/VirtualMemoryTest.c \
	Kernel/Network/Arp.c \
	Kernel/Network/Dns.c \
	Kernel/Network/Ethernet.c \
	Kernel/Network/Ipv4.c \
	Kernel/Network/NetworkTest.c \
	Kernel/Network/Socket.c \
	Kernel/Network/Tcp.c \
	Kernel/Network/Udp.c \
	Kernel/ProcessManagement/ElfLoader.c \
	Kernel/ProcessManagement/Scheduler.c \
	Kernel/ProcessManagement/SchedulerTest.c \
	Kernel/ProcessManagement/Syscall.c \
	Kernel/ProcessManagement/UserModeTest.c \
	Kernel/ProcessManagement/UserProcess.c

ASM_SOURCES := \
	Kernel/Architecture/X86_64/Boot/Entry.asm \
	Kernel/Architecture/X86_64/CPU/ContextSwitch.asm \
	Kernel/Architecture/X86_64/CPU/GdtFlush.asm \
	Kernel/Architecture/X86_64/CPU/UserEntry.asm \
	Kernel/Architecture/X86_64/Interrupts/InterruptStubs.asm

C_OBJECTS   := $(patsubst %.c,$(OBJ_DIR)/%.c.o,$(C_SOURCES))
ASM_OBJECTS := $(patsubst %.asm,$(OBJ_DIR)/%.asm.o,$(ASM_SOURCES))
OBJECTS     := $(ASM_OBJECTS) $(C_OBJECTS)
DEPS        := $(C_OBJECTS:.o=.d)

EXTRA_CFLAGS ?=

CFLAGS := \
	-std=c11 \
	-ffreestanding \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-lto \
	-fno-pic \
	-fno-pie \
	-mno-red-zone \
	-mno-mmx \
	-mno-sse \
	-mno-sse2 \
	-mcmodel=kernel \
	-fcf-protection=none \
	-m64 \
	-g \
	-O0 \
	-Wall \
	-Wextra \
	-Werror \
	-Wshadow \
	-Wconversion \
	-IKernel/Include \
	-IKernel/Architecture/X86_64/Include \
	-IBoot/Limine \
	-MMD \
	-MP \
	$(EXTRA_CFLAGS)

ASFLAGS := -f elf64 -g -F dwarf

LDFLAGS := \
	-m elf_x86_64 \
	-nostdlib \
	-static \
	-z max-page-size=0x1000 \
	-z noexecstack \
	-T $(LINKER_LD)

.PHONY: all kernel iso run debug test test-reboot test-exception test-pagefault clean distclean check-tools

all: $(ISO_IMAGE)

kernel: $(KERNEL_ELF)

iso: $(ISO_IMAGE)

check-tools:
	@missing=0; \
	for tool in $(CC) $(AS) $(LD) $(XORRISO) qemu-system-x86_64 gdb; do \
		if ! command -v "$$tool" >/dev/null 2>&1; then \
			echo "[DOS BUILD] Missing Tool: $$tool"; \
			missing=1; \
		fi; \
	done; \
	if [ "$$missing" -ne 0 ]; then \
		echo "[DOS BUILD] Install Missing Dependencies In Ubuntu 24.04 WSL2:"; \
		echo "  sudo apt update && sudo apt install -y build-essential nasm qemu-system-x86 gdb xorriso mtools dosfstools ovmf"; \
		exit 1; \
	fi

$(OBJ_DIR)/%.c.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.asm.o: %.asm
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(KERNEL_ELF): $(OBJECTS) $(LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) $(OBJECTS) -o $@
	@echo "[DOS BUILD] Linked Freestanding Kernel: $@"

$(LIMINE_CLI):
	@mkdir -p $(LIMINE_DIR)
	git clone --depth=1 --branch=v9.x-binary https://github.com/limine-bootloader/limine.git $(LIMINE_DIR)
	$(MAKE) -C $(LIMINE_DIR)

$(ISO_IMAGE): $(KERNEL_ELF) $(LIMINE_CLI) Boot/Limine/limine.conf
	@rm -rf $(ISO_ROOT)
	@mkdir -p $(ISO_ROOT)/boot/limine $(ISO_ROOT)/EFI/BOOT
	cp $(KERNEL_ELF) $(ISO_ROOT)/boot/Kernel.elf
	cp Boot/Limine/limine.conf $(ISO_ROOT)/boot/limine/limine.conf
	cp $(LIMINE_DIR)/limine-bios.sys $(ISO_ROOT)/boot/limine/
	cp $(LIMINE_DIR)/limine-bios-cd.bin $(ISO_ROOT)/boot/limine/
	cp $(LIMINE_DIR)/limine-uefi-cd.bin $(ISO_ROOT)/boot/limine/
	cp $(LIMINE_DIR)/BOOTX64.EFI $(ISO_ROOT)/EFI/BOOT/
	@if [ -f $(LIMINE_DIR)/BOOTIA32.EFI ]; then cp $(LIMINE_DIR)/BOOTIA32.EFI $(ISO_ROOT)/EFI/BOOT/; fi
	$(XORRISO) -as mkisofs -R -r -J \
		-b boot/limine/limine-bios-cd.bin \
		-no-emul-boot -boot-load-size 4 -boot-info-table -hfsplus \
		-apm-block-size 2048 --efi-boot boot/limine/limine-uefi-cd.bin \
		-efi-boot-part --efi-boot-image --protective-msdos-label \
		$(ISO_ROOT) -o $(ISO_IMAGE)
	$(LIMINE_CLI) bios-install $(ISO_IMAGE)
	@echo "[DOS BUILD] Created Bootable Image: $@"

USER_CFLAGS := \
	-std=c11 \
	-ffreestanding \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-lto \
	-fno-pic \
	-fno-pie \
	-mno-red-zone \
	-mno-mmx \
	-mno-sse \
	-mno-sse2 \
	-fcf-protection=none \
	-m64 \
	-g \
	-O0 \
	-Wall \
	-Wextra \
	-Werror \
	-Wshadow \
	-Wconversion \
	-IUserland/Runtime/Include \
	-IUserland/Graphics/Include

USER_CRT_OBJS := \
	$(OBJ_DIR)/Crt0.asm.o \
	$(OBJ_DIR)/DosUserRuntime.c.o

$(OBJ_DIR)/Crt0.asm.o: Userland/Runtime/Crt0.asm
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(OBJ_DIR)/DosUserRuntime.c.o: Userland/Runtime/DosUserRuntime.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/HelloUser.c.o: Userland/Tests/HelloUser.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/FaultUser.c.o: Userland/Tests/FaultUser.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/NetTest.c.o: Userland/Tests/NetTest.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/Shell.c.o: Userland/Shell/Shell.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/DosGfx.c.o: Userland/Graphics/DosGfx.c Userland/Graphics/Include/DosGfx.h Userland/Graphics/Include/DosFont8x8.h Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/Desktop.c.o: Userland/Desktop/Desktop.c Userland/Graphics/Include/DosGfx.h Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_HELLO_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/HelloUser.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/HelloUser.c.o -o $@

$(USER_FAULT_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/FaultUser.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/FaultUser.c.o -o $@

$(USER_NET_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/NetTest.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/NetTest.c.o -o $@

$(USER_SHELL_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/Shell.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/Shell.c.o -o $@

$(USER_DESKTOP_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/DosGfx.c.o $(OBJ_DIR)/Desktop.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/DosGfx.c.o $(OBJ_DIR)/Desktop.c.o -o $@

$(MAKE_DFS_TOOL): Tools/MakeDfsImage.c Kernel/Include/DfsFormat.h
	@mkdir -p $(BUILD_DIR)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

$(TEST_DISK): $(MAKE_DFS_TOOL) $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF)
	@mkdir -p $(BUILD_DIR)
	$(MAKE_DFS_TOOL) $(TEST_DISK) $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF)

run: $(ISO_IMAGE) $(TEST_DISK)
	./Scripts/RunQEMU.sh $(ISO_IMAGE)

debug: $(ISO_IMAGE) $(TEST_DISK)
	./Scripts/DebugQEMU.sh $(ISO_IMAGE)

test: $(ISO_IMAGE) $(MAKE_DFS_TOOL) $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF)
	$(MAKE_DFS_TOOL) $(TEST_DISK) $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF)
	@echo "[DOS TEST] Booting $(ISO_IMAGE) In QEMU And Testing User-Space Shell..."
	@./Scripts/TestShellQEMU.sh $(ISO_IMAGE) $(TEST_DISK) $(BUILD_DIR)/SerialBoot.log shell
	@test -s $(BUILD_DIR)/SerialBoot.log || (echo "[DOS TEST] FAIL: Empty Or Missing Serial Log" && exit 1)
	@grep -q "DOS - DURGONIX OPERATING SYSTEM" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing DOS Banner" && exit 1)
	@grep -q "\[DOS\] Kernel Entry Reached" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Kernel Entry Marker" && exit 1)
	@grep -q "\[DOS\] Serial Console Initialized" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Serial Marker" && exit 1)
	@grep -q "\[DOS\] Boot Protocol Data Received" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Boot Protocol Marker" && exit 1)
	@grep -q "\[DOS\] GDT And TSS Loaded" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing GDT/TSS Marker" && exit 1)
	@grep -q "\[DOS\] IDT Loaded" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing IDT Marker" && exit 1)
	@grep -q "\[DOS\] CPUID Vendor:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing CPUID Marker" && exit 1)
	@grep -q "\[DOS PMM\] Physical Memory Map:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing PMM Map Marker" && exit 1)
	@grep -q "\[DOS PMM TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing PMM Self-Test Pass Marker" && exit 1)
	@grep -q "\[DOS VMM\] 4-Level Paging Active" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing VMM Active Marker" && exit 1)
	@grep -q "\[DOS VMM TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing VMM Self-Test Pass Marker" && exit 1)
	@grep -q "\[DOS HEAP\] Initialized At" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Heap Init Marker" && exit 1)
	@grep -q "\[DOS HEAP TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Heap Self-Test Pass Marker" && exit 1)
	@grep -q "\[DOS TIMER\] PIT Configured" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing PIT Timer Marker" && exit 1)
	@grep -q "\[DOS SCHED\] Preemptive Round-Robin Scheduler Initialized" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Scheduler Init Marker" && exit 1)
	@grep -q "\[DOS SCHED TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Scheduler Self-Test Pass Marker" && exit 1)
	@grep -q "\[DOS PCI\] Enumerated Devices:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing PCI Enumeration Marker" && exit 1)
	@grep -q "\[DOS AHCI\]" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing AHCI Block Marker" && exit 1)
	@grep -q "\[DOS DRIVERS TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Drivers Self-Test Pass Marker" && exit 1)
	@grep -q "\[DOS VFS\] Mounted Root Filesystem:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing VFS Mount Marker" && exit 1)
	@grep -q "\[DOS DFS TEST\] PASS: Read-Only" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing DFS Read-Only Test Marker" && exit 1)
	@grep -q "\[DOS DFS TEST\] PASS: Read-Write" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing DFS Read-Write Test Marker" && exit 1)
	@grep -q "\[DOS SYSCALL\] SYSCALL/SYSRET Configured" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Syscall Init Marker" && exit 1)
	@grep -q "\[USER ELF\] Hello From Ring 3 User Space!" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Ring 3 ELF Output" && exit 1)
	@grep -q "\[DOS USER FAULT\] Fault Originated In Ring 3" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Ring 3 Fault Containment Marker" && exit 1)
	@grep -q "\[DOS USER TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing User Mode Test Pass Marker" && exit 1)
	@grep -q "\[DOS\] Launching User-Space Shell (/System/Shell.elf)" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Shell Launch Marker" && exit 1)
	@grep -q "\[DOS RTC\] Current UTC Date/Time:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing RTC Clock Marker" && exit 1)
	@grep -q "\[DOS NET TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Kernel Network Self-Test Pass Marker" && exit 1)
	@grep -q "\[DOS SHELL\] Started In Ring 3" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Ring 3 Shell Banner" && exit 1)
	@grep -q "\[USER NET TEST\] PASS:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing User-Space Network Test Pass Marker" && exit 1)
	@grep -q "\[DOS DESKTOP\] Rendered Windows, Shapes, Text, And Cursor (PixelVerify=PASS)" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Desktop Pixel Verify Marker" && exit 1)
	@grep -q "\[DOS DESKTOP\] Input Event Routed To Active Window (Events=3, ActiveWin=1, Clicks=1)" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Desktop Input Routing Marker" && exit 1)
	@grep -q "\[DOS SHELL\] Child Process Faulted.*Shell Recovered Safely" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Shell Fault Recovery Marker" && exit 1)
	@grep -q "\[DOS\] Milestone 12 Graphics And Desktop Initialized" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Milestone 12 Marker" && exit 1)
	@grep -q "\[DOS\] Idle Halt Loop Entered" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Idle Halt Marker" && exit 1)
	@echo "[DOS TEST] PASS: Milestone 12 Graphics, Input Routing, And Desktop Utilities Verified."
	@cat $(BUILD_DIR)/SerialBoot.log

test-reboot: $(ISO_IMAGE) $(MAKE_DFS_TOOL) $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF)
	$(MAKE_DFS_TOOL) $(TEST_DISK) $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF)
	@./Scripts/TestShellQEMU.sh $(ISO_IMAGE) $(TEST_DISK) $(BUILD_DIR)/SerialReboot.log reboot
	@grep -q "\[DOS POWER\] Reboot Requested Via System Call" $(BUILD_DIR)/SerialReboot.log || (cat $(BUILD_DIR)/SerialReboot.log && echo "[DOS TEST] FAIL: Missing Reboot Marker" && exit 1)

test-exception:
	@echo "[DOS TEST] Building Fault-Injection Kernel (#UD)..."
	@$(MAKE) clean
	@$(MAKE) EXTRA_CFLAGS="-DDOS_TEST_FAULT_UD" $(ISO_IMAGE)
	@rm -f $(BUILD_DIR)/SerialException.log
	@DOS_QEMU_TIMEOUT=12s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialException.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
	@test -s $(BUILD_DIR)/SerialException.log || (echo "[DOS TEST] FAIL: Empty Exception Log" && exit 1)
	@grep -q "\[DOS EXCEPTION\] UNHANDLED CPU EXCEPTION" $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Missing Exception Banner" && exit 1)
	@grep -q "Vector: 6 (#UD - Invalid Opcode)" $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Missing #UD Vector Line" && exit 1)
	@grep -q "\[DOS EXCEPTION\] System Halted." $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Missing Halt Confirmation" && exit 1)
	@! grep -q "Execution Continued After #UD" $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Execution Continued Past Exception" && exit 1)
	@echo "[DOS TEST] PASS: Deliberate #UD Exception Produced Diagnostics And Halted."
	@cat $(BUILD_DIR)/SerialException.log
	@$(MAKE) clean
	@$(MAKE) $(ISO_IMAGE) $(TEST_DISK)

test-pagefault:
	@echo "[DOS TEST] Building Page-Fault Injection Kernel (#PF)..."
	@$(MAKE) clean
	@$(MAKE) EXTRA_CFLAGS="-DDOS_TEST_FAULT_PF" $(ISO_IMAGE)
	@rm -f $(BUILD_DIR)/SerialPageFault.log
	@DOS_QEMU_TIMEOUT=12s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialPageFault.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
	@test -s $(BUILD_DIR)/SerialPageFault.log || (echo "[DOS TEST] FAIL: Empty Page-Fault Log" && exit 1)
	@grep -q "Vector: 14 (#PF - Page Fault)" $(BUILD_DIR)/SerialPageFault.log || (cat $(BUILD_DIR)/SerialPageFault.log && echo "[DOS TEST] FAIL: Missing #PF Vector Line" && exit 1)
	@grep -q "Page Fault Address (CR2): 0x0000000060000000" $(BUILD_DIR)/SerialPageFault.log || (cat $(BUILD_DIR)/SerialPageFault.log && echo "[DOS TEST] FAIL: Missing CR2 Fault Address" && exit 1)
	@grep -q "\[DOS #PF DIAGNOSIS\] Supervisor Write Hit Non-Present Page" $(BUILD_DIR)/SerialPageFault.log || (cat $(BUILD_DIR)/SerialPageFault.log && echo "[DOS TEST] FAIL: Missing #PF Diagnosis" && exit 1)
	@grep -q "\[DOS EXCEPTION\] System Halted." $(BUILD_DIR)/SerialPageFault.log || (cat $(BUILD_DIR)/SerialPageFault.log && echo "[DOS TEST] FAIL: Missing Halt Confirmation" && exit 1)
	@! grep -q "Execution Continued After #PF" $(BUILD_DIR)/SerialPageFault.log || (cat $(BUILD_DIR)/SerialPageFault.log && echo "[DOS TEST] FAIL: Execution Continued Past #PF" && exit 1)
	@echo "[DOS TEST] PASS: Deliberate #PF Produced CR2 Diagnostics And Halted."
	@cat $(BUILD_DIR)/SerialPageFault.log
	@$(MAKE) clean
	@$(MAKE) $(ISO_IMAGE) $(TEST_DISK)

clean:
	rm -rf $(OBJ_DIR) $(ISO_ROOT) $(KERNEL_ELF) $(ISO_IMAGE) $(TEST_DISK) $(MAKE_DFS_TOOL) $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF) $(BUILD_DIR)/SerialBoot.log $(BUILD_DIR)/SerialReboot.log $(BUILD_DIR)/SerialException.log $(BUILD_DIR)/SerialPageFault.log $(BUILD_DIR)/OVMF_VARS.fd

distclean: clean
	rm -rf $(LIMINE_DIR)

-include $(DEPS)
