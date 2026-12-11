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
ESP_IMG     := $(BUILD_DIR)/EfiBoot.img

KERNEL_ELF    := $(BUILD_DIR)/Kernel.elf
UEFI_BOOT_EFI := $(BUILD_DIR)/BOOTX64.EFI
ISO_IMAGE     := $(BUILD_DIR)/DOSV1.iso
TEST_DISK     := $(BUILD_DIR)/TestDisk.img
TEST_DISK_VDI := $(BUILD_DIR)/TestDisk.vdi
BOOT_DISK_IMG := $(BUILD_DIR)/DOSBootableDisk.img
BOOT_DISK_VDI := $(BUILD_DIR)/DOSBootableDisk.vdi
TEST_DISK_VDI_UUID := bec8520b-9a0c-4006-abab-4de60a54b2bd
BOOT_DISK_VDI_UUID := 444f5356-3100-4000-8000-000000000002
MAKE_DFS_TOOL := $(BUILD_DIR)/MakeDfsImage
USER_HELLO_ELF := $(BUILD_DIR)/HelloUser.elf
USER_FAULT_ELF := $(BUILD_DIR)/FaultUser.elf
USER_NET_ELF   := $(BUILD_DIR)/NetTest.elf
USER_SHELL_ELF := $(BUILD_DIR)/Shell.elf
USER_DESKTOP_ELF := $(BUILD_DIR)/Desktop.elf
USER_SECURITY_ELF := $(BUILD_DIR)/SecurityTest.elf
USER_DEPTH_ELF := $(BUILD_DIR)/DepthBomb.elf
USER_SYSINFO_ELF := $(BUILD_DIR)/SysInfo.elf
HOST_UNIT_BIN  := $(BUILD_DIR)/HostUnitTests
LINKER_LD     := Kernel/Linker.ld
USER_LINKER_LD := Userland/UserLinker.ld

C_SOURCES := \
	Kernel/Architecture/X86_64/Boot/DosBootAdapter.c \
	Kernel/Architecture/X86_64/CPU/Cpuid.c \
	Kernel/Architecture/X86_64/CPU/Gdt.c \
	Kernel/Architecture/X86_64/Interrupts/Exceptions.c \
	Kernel/Architecture/X86_64/Interrupts/Idt.c \
	Kernel/Architecture/X86_64/Interrupts/Pic.c \
	Kernel/Core/AcpiPower.c \
	Kernel/Core/FreestandingRuntime.c \
	Kernel/Core/KernelMain.c \
	Kernel/Core/Panic.c \
	Kernel/Drivers/Bus/Pci.c \
	Kernel/Drivers/DeviceDriver.c \
	Kernel/Drivers/DriversTest.c \
	Kernel/Drivers/Graphics/BootConsole.c \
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

.PHONY: all kernel bootloader iso boot-disk vdi run run-gui run-window debug test test-reboot test-boot-fail test-disk-boot test-exception test-pagefault test-unit test-security test-stress test-bench test-all clean distclean check-tools

all: $(ISO_IMAGE) $(BOOT_DISK_IMG) $(TEST_DISK_VDI)

kernel: $(KERNEL_ELF)

bootloader: $(UEFI_BOOT_EFI)

iso: $(ISO_IMAGE)

boot-disk: $(BOOT_DISK_IMG)

vdi: $(TEST_DISK_VDI) $(BOOT_DISK_VDI)

check-tools:
	@missing=0; \
	for tool in $(CC) $(AS) $(LD) $(XORRISO) qemu-system-x86_64 qemu-img python3 gdb mkfs.fat mmd mcopy sgdisk; do \
		if ! command -v "$$tool" >/dev/null 2>&1; then \
			echo "[DOS BUILD] Missing Tool: $$tool"; \
			missing=1; \
		fi; \
	done; \
	if [ "$$missing" -ne 0 ]; then \
		echo "[DOS BUILD] Install Missing Dependencies In Ubuntu 24.04 WSL2:"; \
		echo "  sudo apt update && sudo apt install -y build-essential nasm qemu-system-x86 qemu-utils python3 gdisk gdb xorriso mtools dosfstools ovmf"; \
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

UEFI_CFLAGS := \
	-std=c11 \
	-ffreestanding \
	-fno-ident \
	-fno-asynchronous-unwind-tables \
	-fno-stack-protector \
	-fno-stack-check \
	-fno-jump-tables \
	-mno-stack-arg-probe \
	-fno-lto \
	-fpic \
	-fshort-wchar \
	-mabi=ms \
	-mno-red-zone \
	-mno-mmx \
	-mno-sse \
	-mno-sse2 \
	-fcf-protection=none \
	-m64 \
	-O2 \
	-Wall \
	-Wextra \
	-Werror \
	-Wshadow \
	-Wconversion \
	-IKernel/Include \
	-IBoot/Uefi

$(OBJ_DIR)/Boot/Uefi/UefiBoot.c.o: Boot/Uefi/UefiBoot.c Boot/Uefi/UefiSpec.h Kernel/Include/BootInfo.h
	@mkdir -p $(dir $@)
	$(CC) $(UEFI_CFLAGS) -c $< -o $@

$(OBJ_DIR)/Boot/Uefi/BootJump.asm.o: Boot/Uefi/BootJump.asm
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(UEFI_BOOT_EFI): $(OBJ_DIR)/Boot/Uefi/UefiBoot.c.o $(OBJ_DIR)/Boot/Uefi/BootJump.asm.o
	@mkdir -p $(dir $@)
	$(LD) -m i386pep --subsystem=10 --image-base=0x100000 -e efi_main $(OBJ_DIR)/Boot/Uefi/BootJump.asm.o $(OBJ_DIR)/Boot/Uefi/UefiBoot.c.o -o $@
	@echo "[DOS BUILD] Linked Custom PE32+ UEFI Bootloader: $@"

$(ESP_IMG): $(KERNEL_ELF) $(UEFI_BOOT_EFI)
	@mkdir -p $(dir $@)
	dd if=/dev/zero of=$(ESP_IMG) bs=1M count=8 status=none
	mkfs.fat -F 12 -n "DOS_BOOT" $(ESP_IMG) >/dev/null
	mmd -i $(ESP_IMG) ::/EFI ::/EFI/BOOT ::/boot
	mcopy -i $(ESP_IMG) $(UEFI_BOOT_EFI) ::/EFI/BOOT/BOOTX64.EFI
	mcopy -i $(ESP_IMG) $(KERNEL_ELF) ::/boot/Kernel.elf
	mcopy -i $(ESP_IMG) $(KERNEL_ELF) ::/boot/Kernel.bak

$(ISO_IMAGE): $(ESP_IMG) $(KERNEL_ELF) $(UEFI_BOOT_EFI)
	@rm -rf $(ISO_ROOT)
	@mkdir -p $(ISO_ROOT)/boot $(ISO_ROOT)/EFI/BOOT
	cp $(ESP_IMG) $(ISO_ROOT)/boot/EfiBoot.img
	cp $(KERNEL_ELF) $(ISO_ROOT)/boot/Kernel.elf
	cp $(UEFI_BOOT_EFI) $(ISO_ROOT)/EFI/BOOT/BOOTX64.EFI
	$(XORRISO) -as mkisofs -R -J \
		-e boot/EfiBoot.img -no-emul-boot \
		-isohybrid-gpt-basdat \
		$(ISO_ROOT) -o $(ISO_IMAGE)
	@echo "[DOS BUILD] Created Self-Hosted UEFI ISO (No Limine): $@"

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

$(OBJ_DIR)/SecurityTest.c.o: Userland/Tests/SecurityTest.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/DepthBomb.c.o: Userland/Tests/DepthBomb.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/SysInfo.c.o: Userland/Tests/SysInfo.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/Shell.c.o: Userland/Shell/Shell.c Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/DosGfx.c.o: Userland/Graphics/DosGfx.c Userland/Graphics/Include/DosGfx.h Userland/Graphics/Include/DosFont8x8.h Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/Desktop.c.o: Userland/Desktop/Desktop.c Userland/Desktop/DesktopInternal.h Userland/Graphics/Include/DosGfx.h Userland/Graphics/Include/DosFont8x8.h Kernel/Include/DosSharedFont8x8.h Userland/Runtime/Include/DosUserRuntime.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/WindowManager.c.o: Userland/Desktop/WindowManager.c Userland/Desktop/DesktopInternal.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/TerminalApp.c.o: Userland/Desktop/TerminalApp.c Userland/Desktop/DesktopInternal.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/FileExplorerApp.c.o: Userland/Desktop/FileExplorerApp.c Userland/Desktop/DesktopInternal.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/SysMonitorApp.c.o: Userland/Desktop/SysMonitorApp.c Userland/Desktop/DesktopInternal.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/LoginScreen.c.o: Userland/Desktop/LoginScreen.c Userland/Desktop/DesktopInternal.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/TextEditorApp.c.o: Userland/Desktop/TextEditorApp.c Userland/Desktop/DesktopInternal.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(OBJ_DIR)/CalculatorApp.c.o: Userland/Desktop/CalculatorApp.c Userland/Desktop/DesktopInternal.h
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

$(USER_SECURITY_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/SecurityTest.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/SecurityTest.c.o -o $@

$(USER_DEPTH_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/DepthBomb.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/DepthBomb.c.o -o $@

$(USER_SYSINFO_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/SysInfo.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/SysInfo.c.o -o $@

$(USER_SHELL_ELF): $(USER_CRT_OBJS) $(OBJ_DIR)/Shell.c.o $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(OBJ_DIR)/Shell.c.o -o $@

DESKTOP_OBJS := \
	$(OBJ_DIR)/DosGfx.c.o \
	$(OBJ_DIR)/Desktop.c.o \
	$(OBJ_DIR)/WindowManager.c.o \
	$(OBJ_DIR)/TerminalApp.c.o \
	$(OBJ_DIR)/FileExplorerApp.c.o \
	$(OBJ_DIR)/SysMonitorApp.c.o \
	$(OBJ_DIR)/TextEditorApp.c.o \
	$(OBJ_DIR)/CalculatorApp.c.o \
	$(OBJ_DIR)/LoginScreen.c.o

SYSTEM_ELFS := $(USER_HELLO_ELF) $(USER_FAULT_ELF) $(USER_NET_ELF) $(USER_SHELL_ELF) $(USER_DESKTOP_ELF) $(USER_SECURITY_ELF) $(USER_DEPTH_ELF) $(USER_SYSINFO_ELF)

$(USER_DESKTOP_ELF): $(USER_CRT_OBJS) $(DESKTOP_OBJS) $(USER_LINKER_LD)
	@mkdir -p $(dir $@)
	$(LD) -m elf_x86_64 -nostdlib -static -z max-page-size=0x1000 -z noexecstack -T $(USER_LINKER_LD) $(USER_CRT_OBJS) $(DESKTOP_OBJS) -o $@

$(MAKE_DFS_TOOL): Tools/MakeDfsImage.c Kernel/Include/DfsFormat.h
	@mkdir -p $(BUILD_DIR)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror $< -o $@

$(TEST_DISK): $(MAKE_DFS_TOOL) $(SYSTEM_ELFS)
	@mkdir -p $(BUILD_DIR)
	$(MAKE_DFS_TOOL) $(TEST_DISK) $(SYSTEM_ELFS)

$(BOOT_DISK_IMG): $(KERNEL_ELF) $(UEFI_BOOT_EFI) $(TEST_DISK) Scripts/InstallDOS.sh
	./Scripts/InstallDOS.sh --target $(BOOT_DISK_IMG) --kernel $(KERNEL_ELF) --efi $(UEFI_BOOT_EFI) --dfs $(TEST_DISK) --confirm-disposable-file

$(TEST_DISK_VDI): $(TEST_DISK) Scripts/ConvertToVdi.py
	@python3 Scripts/ConvertToVdi.py $(TEST_DISK) $(TEST_DISK_VDI) $(TEST_DISK_VDI_UUID)

$(BOOT_DISK_VDI): $(BOOT_DISK_IMG) Scripts/ConvertToVdi.py
	@python3 Scripts/ConvertToVdi.py $(BOOT_DISK_IMG) $(BOOT_DISK_VDI) $(BOOT_DISK_VDI_UUID)

run: $(ISO_IMAGE) $(TEST_DISK)
	./Scripts/RunQEMU.sh $(ISO_IMAGE)

run-gui: $(ISO_IMAGE) $(TEST_DISK)
	DISPLAY=$${DISPLAY:-:0} DOS_QEMU_DISPLAY="sdl,show-cursor=off,window-close=on" DOS_QEMU_FULLSCREEN=1 ./Scripts/RunQEMU.sh $(ISO_IMAGE)

run-window: $(ISO_IMAGE) $(TEST_DISK)
	DISPLAY=$${DISPLAY:-:0} DOS_QEMU_DISPLAY="sdl,show-cursor=off,window-close=on" ./Scripts/RunQEMU.sh $(ISO_IMAGE)

debug: $(ISO_IMAGE) $(TEST_DISK)
	./Scripts/DebugQEMU.sh $(ISO_IMAGE)

test:
	@echo "[DOS TEST] Building Destructive Self-Test Kernel For Disposable Scratch Disk..."
	@$(MAKE) clean
	@$(MAKE) EXTRA_CFLAGS="-DDOS_ENABLE_DESTRUCTIVE_TESTS" $(ISO_IMAGE) $(MAKE_DFS_TOOL) $(SYSTEM_ELFS)
	$(MAKE_DFS_TOOL) $(TEST_DISK) $(SYSTEM_ELFS)
	@echo "[DOS TEST] Booting $(ISO_IMAGE) In QEMU And Testing User-Space Shell..."
	@./Scripts/TestShellQEMU.sh $(ISO_IMAGE) $(TEST_DISK) $(BUILD_DIR)/SerialBoot.log shell
	@test -s $(BUILD_DIR)/SerialBoot.log || (echo "[DOS TEST] FAIL: Empty Or Missing Serial Log" && exit 1)
	@grep -q "\[DOS BOOTLOADER\] DOS Custom UEFI Bootloader V1.0.0 Started (No Limine)" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Custom Bootloader Banner" && exit 1)
	@grep -q "DOS - DURGONIX OPERATING SYSTEM" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing DOS Banner" && exit 1)
	@grep -q "\[DOS\] Boot Protocol: DOS Boot Protocol V1" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing DOS Boot Protocol Marker" && exit 1)
	@grep -q "\[DOS\] Bootloader: DOS UEFI Bootloader 1.0.0" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Custom Bootloader ID Marker" && exit 1)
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
	@grep -q "\[DOS DESKTOP\] Playing Boot Splash Animation..." $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Boot Splash Animation Marker" && exit 1)
	@grep -q "\[DOS DESKTOP\] Rendered Desktop, Dock, Terminal, And Cursor (PixelVerify=PASS)" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Desktop Pixel Verify Marker" && exit 1)
	@grep -q "\[DOS DESKTOP\] Terminal Command Executed: help" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Graphical Terminal Execution Marker" && exit 1)
	@grep -q "\[DOS SHELL\] Child Process Faulted.*Shell Recovered Safely" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Shell Fault Recovery Marker" && exit 1)
	@grep -q "\[DOS\] Milestone 13 Custom Bootloader And Installation Initialized" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Milestone 13 Marker" && exit 1)
	@grep -q "\[DOS\] Idle Halt Loop Entered" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Idle Halt Marker" && exit 1)
	@echo "[DOS TEST] PASS: Milestone 13 Self-Hosted UEFI Bootloader, Shell, Net, And Desktop Verified."
	@cat $(BUILD_DIR)/SerialBoot.log
	@$(MAKE) clean
	@$(MAKE)

test-unit: $(MAKE_DFS_TOOL) Tests/HostUnitTests.c Kernel/Include/DfsFormat.h
	@mkdir -p $(BUILD_DIR)
	$(CC) -std=c11 -O1 -g -Wall -Wextra -Werror -Wshadow -Wconversion -fsanitize=address,undefined Tests/HostUnitTests.c -o $(HOST_UNIT_BIN)
	./$(HOST_UNIT_BIN)

test-security: $(ISO_IMAGE) $(TEST_DISK)
	@echo "[DOS TEST] Verifying Ring 3 Security Bounds & Exec Recursion Cap..."
	@$(MAKE_DFS_TOOL) $(TEST_DISK) $(SYSTEM_ELFS)
	@./Scripts/TestShellQEMU.sh $(ISO_IMAGE) $(TEST_DISK) $(BUILD_DIR)/SerialSecurity.log security
	@grep -q "\[USER SECURITY TEST\] PASS:" $(BUILD_DIR)/SerialSecurity.log || (cat $(BUILD_DIR)/SerialSecurity.log && echo "[DOS TEST] FAIL: Missing Security Test Pass Marker" && exit 1)

test-stress:
	@echo "[DOS TEST] Building Stress Kernel (-DDOS_ENABLE_DESTRUCTIVE_TESTS -DDOS_ENABLE_STRESS_TESTS)..."
	@$(MAKE) clean
	@$(MAKE) EXTRA_CFLAGS="-DDOS_ENABLE_DESTRUCTIVE_TESTS -DDOS_ENABLE_STRESS_TESTS" $(ISO_IMAGE) $(TEST_DISK)
	@rm -f $(BUILD_DIR)/SerialStress.log
	@DOS_QEMU_NO_REBOOT=1 DOS_QEMU_TIMEOUT=20s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialStress.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
	@grep -q "\[DOS STRESS TEST\] PASS:" $(BUILD_DIR)/SerialStress.log || (cat $(BUILD_DIR)/SerialStress.log && echo "[DOS TEST] FAIL: Missing Stress Test Pass Marker" && exit 1)
	@echo "[DOS TEST] PASS: Stress Suite Verified."
	@$(MAKE) clean
	@$(MAKE)

test-bench:
	@echo "[DOS TEST] Building RDTSC Micro-Benchmark Kernel (-DDOS_ENABLE_BENCHMARKS)..."
	@$(MAKE) clean
	@$(MAKE) EXTRA_CFLAGS="-DDOS_ENABLE_BENCHMARKS" $(ISO_IMAGE) $(TEST_DISK)
	@rm -f $(BUILD_DIR)/SerialBench.log
	@DOS_QEMU_NO_REBOOT=1 DOS_QEMU_TIMEOUT=20s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialBench.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
	@grep -q "\[DOS BENCH\] PASS:" $(BUILD_DIR)/SerialBench.log || (cat $(BUILD_DIR)/SerialBench.log && echo "[DOS TEST] FAIL: Missing Benchmark Pass Marker" && exit 1)
	@grep "\[DOS BENCH\]" $(BUILD_DIR)/SerialBench.log
	@$(MAKE) clean
	@$(MAKE)

test-all:
	@chmod +x Scripts/RunAllTests.sh
	@./Scripts/RunAllTests.sh

test-boot-fail: $(UEFI_BOOT_EFI)
	@echo "[DOS TEST] Verifying Bootloader Recoverable Diagnostic On Missing Kernel..."
	@rm -f $(BUILD_DIR)/FailEsp.img $(BUILD_DIR)/SerialBootFail.log
	@dd if=/dev/zero of=$(BUILD_DIR)/FailEsp.img bs=1M count=4 status=none
	@mkfs.fat -F 12 -n "DOS_FAIL" $(BUILD_DIR)/FailEsp.img >/dev/null
	@mmd -i $(BUILD_DIR)/FailEsp.img ::/EFI ::/EFI/BOOT
	@mcopy -i $(BUILD_DIR)/FailEsp.img $(UEFI_BOOT_EFI) ::/EFI/BOOT/BOOTX64.EFI
	@OVMF_BIN=$$(ls /usr/share/OVMF/OVMF_CODE_4M.fd /usr/share/OVMF/OVMF_CODE.fd /usr/share/ovmf/OVMF.fd 2>/dev/null | head -n1); \
	timeout 12s qemu-system-x86_64 -machine q35 -cpu qemu64 -m 256M -drive "if=pflash,format=raw,readonly=on,file=$${OVMF_BIN}" -drive "file=$(BUILD_DIR)/FailEsp.img,format=raw,if=ide" -display none -no-reboot -no-shutdown -serial file:$(BUILD_DIR)/SerialBootFail.log || true
	@grep -qF '[DOS BOOTLOADER] RECOVERABLE ERROR: Missing \boot\Kernel.elf And \boot\Kernel.bak' $(BUILD_DIR)/SerialBootFail.log || (cat $(BUILD_DIR)/SerialBootFail.log && echo "[DOS TEST] FAIL: Missing Recoverable Boot Diagnostic" && exit 1)
	@echo "[DOS TEST] PASS: Bootloader Produced Recoverable Missing-Kernel Diagnostic."

test-disk-boot: $(BOOT_DISK_IMG)
	@echo "[DOS TEST] Verifying Direct GPT Bootable Disk Image Boot In OVMF..."
	@rm -f $(BUILD_DIR)/SerialDiskBoot.log
	@OVMF_BIN=$$(ls /usr/share/OVMF/OVMF_CODE_4M.fd /usr/share/OVMF/OVMF_CODE.fd /usr/share/ovmf/OVMF.fd 2>/dev/null | head -n1); \
	timeout 10s qemu-system-x86_64 -machine q35 -cpu qemu64 -m 256M -drive "if=pflash,format=raw,readonly=on,file=$${OVMF_BIN}" -drive "file=$(BOOT_DISK_IMG),format=raw,if=none,id=dosdisk" -device "ide-hd,drive=dosdisk,bus=ide.0" -display none -no-reboot -no-shutdown -serial file:$(BUILD_DIR)/SerialDiskBoot.log || true
	@grep -q "\[DOS BOOTLOADER\] DOS Custom UEFI Bootloader V1.0.0 Started (No Limine)" $(BUILD_DIR)/SerialDiskBoot.log || (cat $(BUILD_DIR)/SerialDiskBoot.log && echo "[DOS TEST] FAIL: GPT Disk Did Not Boot Custom UEFI Bootloader" && exit 1)
	@grep -q "\[DOS\] Bootloader: DOS UEFI Bootloader 1.0.0" $(BUILD_DIR)/SerialDiskBoot.log || (cat $(BUILD_DIR)/SerialDiskBoot.log && echo "[DOS TEST] FAIL: GPT Disk Kernel Handoff Failed" && exit 1)
	@echo "[DOS TEST] PASS: Direct Bootable GPT Disk Image Verified In OVMF."

test-reboot: $(ISO_IMAGE) $(MAKE_DFS_TOOL) $(SYSTEM_ELFS)
	$(MAKE_DFS_TOOL) $(TEST_DISK) $(SYSTEM_ELFS)
	@./Scripts/TestShellQEMU.sh $(ISO_IMAGE) $(TEST_DISK) $(BUILD_DIR)/SerialReboot.log reboot
	@grep -q "\[DOS POWER\] Reboot Requested Via System Call" $(BUILD_DIR)/SerialReboot.log || (cat $(BUILD_DIR)/SerialReboot.log && echo "[DOS TEST] FAIL: Missing Reboot Marker" && exit 1)

test-exception:
	@echo "[DOS TEST] Building Fault-Injection Kernel (#UD)..."
	@$(MAKE) clean
	@$(MAKE) EXTRA_CFLAGS="-DDOS_TEST_FAULT_UD" $(ISO_IMAGE)
	@rm -f $(BUILD_DIR)/SerialException.log
	@DOS_QEMU_NO_REBOOT=1 DOS_QEMU_TIMEOUT=12s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialException.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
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
	@DOS_QEMU_NO_REBOOT=1 DOS_QEMU_TIMEOUT=12s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialPageFault.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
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
	rm -rf $(OBJ_DIR) $(ISO_ROOT) $(KERNEL_ELF) $(UEFI_BOOT_EFI) $(ESP_IMG) $(ISO_IMAGE) $(TEST_DISK) $(TEST_DISK_VDI) $(BOOT_DISK_IMG) $(BOOT_DISK_VDI) $(MAKE_DFS_TOOL) $(HOST_UNIT_BIN) $(SYSTEM_ELFS) $(BUILD_DIR)/FailEsp.img $(BUILD_DIR)/SerialBoot.log $(BUILD_DIR)/SerialBootFail.log $(BUILD_DIR)/SerialDiskBoot.log $(BUILD_DIR)/SerialReboot.log $(BUILD_DIR)/SerialException.log $(BUILD_DIR)/SerialPageFault.log $(BUILD_DIR)/SerialSecurity.log $(BUILD_DIR)/SerialStress.log $(BUILD_DIR)/SerialBench.log $(BUILD_DIR)/OVMF_VARS.fd

distclean: clean

-include $(DEPS)
