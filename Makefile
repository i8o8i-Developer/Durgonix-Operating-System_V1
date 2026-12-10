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

KERNEL_ELF  := $(BUILD_DIR)/Kernel.elf
ISO_IMAGE   := $(BUILD_DIR)/DOSV1.iso
LINKER_LD   := Kernel/Linker.ld

C_SOURCES := \
	Kernel/Architecture/X86_64/Boot/LimineAdapter.c \
	Kernel/Architecture/X86_64/CPU/Cpuid.c \
	Kernel/Architecture/X86_64/CPU/Gdt.c \
	Kernel/Architecture/X86_64/Interrupts/Exceptions.c \
	Kernel/Architecture/X86_64/Interrupts/Idt.c \
	Kernel/Core/FreestandingRuntime.c \
	Kernel/Core/KernelMain.c \
	Kernel/Core/Panic.c \
	Kernel/Drivers/Serial/Serial.c

ASM_SOURCES := \
	Kernel/Architecture/X86_64/Boot/Entry.asm \
	Kernel/Architecture/X86_64/CPU/GdtFlush.asm \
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

.PHONY: all kernel iso run debug test test-exception clean distclean check-tools

all: $(ISO_IMAGE)

kernel: $(KERNEL_ELF)

iso: $(ISO_IMAGE)

check-tools:
	@missing=0; \
	for tool in $(CC) $(AS) $(LD) $(XORRISO) qemu-system-x86_64 gdb; do \
		if ! command -v "$$tool" >/dev/null 2>&1; then \
			echo "[DOS BUILD] Missing tool: $$tool"; \
			missing=1; \
		fi; \
	done; \
	if [ "$$missing" -ne 0 ]; then \
		echo "[DOS BUILD] Install missing dependencies in Ubuntu 24.04 WSL2:"; \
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
	@echo "[DOS BUILD] Linked freestanding kernel: $@"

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
	@echo "[DOS BUILD] Created bootable image: $@"

run: $(ISO_IMAGE)
	./Scripts/RunQEMU.sh $(ISO_IMAGE)

debug: $(ISO_IMAGE)
	./Scripts/DebugQEMU.sh $(ISO_IMAGE)

test: $(ISO_IMAGE)
	@echo "[DOS TEST] Booting $(ISO_IMAGE) in QEMU and capturing COM1 serial log..."
	@rm -f $(BUILD_DIR)/SerialBoot.log
	@DOS_QEMU_TIMEOUT=12s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialBoot.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
	@test -s $(BUILD_DIR)/SerialBoot.log || (echo "[DOS TEST] FAIL: Empty or missing serial log" && exit 1)
	@grep -q "DOS - DURGONIX OPERATING SYSTEM" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing DOS banner" && exit 1)
	@grep -q "\[DOS\] Kernel Entry Reached" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing kernel entry marker" && exit 1)
	@grep -q "\[DOS\] Serial Console Initialized" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing serial marker" && exit 1)
	@grep -q "\[DOS\] Boot Protocol Data Received" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing boot protocol marker" && exit 1)
	@grep -q "\[DOS\] GDT And TSS Loaded" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing GDT/TSS marker" && exit 1)
	@grep -q "\[DOS\] IDT Loaded" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing IDT marker" && exit 1)
	@grep -q "\[DOS\] CPUID Vendor:" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing CPUID marker" && exit 1)
	@grep -q "\[DOS\] Milestone 2 CPU Foundations Initialized" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing Milestone 2 marker" && exit 1)
	@grep -q "\[DOS\] Idle Halt Loop Entered" $(BUILD_DIR)/SerialBoot.log || (cat $(BUILD_DIR)/SerialBoot.log && echo "[DOS TEST] FAIL: Missing idle halt marker" && exit 1)
	@echo "[DOS TEST] PASS: Milestone 2 serial boot verified."
	@cat $(BUILD_DIR)/SerialBoot.log

test-exception:
	@echo "[DOS TEST] Building fault-injection kernel (#UD)..."
	@$(MAKE) clean
	@$(MAKE) EXTRA_CFLAGS="-DDOS_TEST_FAULT_UD" $(ISO_IMAGE)
	@rm -f $(BUILD_DIR)/SerialException.log
	@DOS_QEMU_TIMEOUT=12s DOS_SERIAL_LOG=$(BUILD_DIR)/SerialException.log ./Scripts/RunQEMU.sh $(ISO_IMAGE) || true
	@test -s $(BUILD_DIR)/SerialException.log || (echo "[DOS TEST] FAIL: Empty exception log" && exit 1)
	@grep -q "\[DOS EXCEPTION\] UNHANDLED CPU EXCEPTION" $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Missing exception banner" && exit 1)
	@grep -q "Vector: 6 (#UD - Invalid Opcode)" $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Missing #UD vector line" && exit 1)
	@grep -q "\[DOS EXCEPTION\] System Halted." $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Missing halt confirmation" && exit 1)
	@! grep -q "Execution continued after #UD" $(BUILD_DIR)/SerialException.log || (cat $(BUILD_DIR)/SerialException.log && echo "[DOS TEST] FAIL: Execution continued past exception" && exit 1)
	@echo "[DOS TEST] PASS: Deliberate #UD exception produced diagnostics and halted."
	@cat $(BUILD_DIR)/SerialException.log
	@$(MAKE) clean
	@$(MAKE) $(ISO_IMAGE)

clean:
	rm -rf $(OBJ_DIR) $(ISO_ROOT) $(KERNEL_ELF) $(ISO_IMAGE) $(BUILD_DIR)/SerialBoot.log $(BUILD_DIR)/SerialException.log $(BUILD_DIR)/OVMF_VARS.fd

distclean: clean
	rm -rf $(LIMINE_DIR)

-include $(DEPS)
