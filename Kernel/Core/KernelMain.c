#include "AhciStorage.h"
#include "ArchTypes.h"
#include "BlockDevice.h"
#include "BootConsole.h"
#include "BootInfo.h"
#include "CpuControl.h"
#include "Cpuid.h"
#include "DeviceDriver.h"
#include "DriversTest.h"
#include "E1000Net.h"
#include "FileSystemTest.h"
#include "Framebuffer.h"
#include "Gdt.h"
#include "Idt.h"
#include "InputEvent.h"
#include "KernelHeap.h"
#include "KernelHeapTest.h"
#include "Keyboard.h"
#include "NetDevice.h"
#include "NetworkTest.h"
#include "Panic.h"
#include "Pci.h"
#include "PhysicalMemoryManager.h"
#include "PhysicalMemoryTest.h"
#include "Pic.h"
#include "Ps2Mouse.h"
#include "RtcClock.h"
#include "Scheduler.h"
#include "SchedulerTest.h"
#include "Serial.h"
#include "Syscall.h"
#include "Timer.h"
#include "UserModeTest.h"
#include "UserProcess.h"
#include "VirtualMemoryManager.h"
#include "VirtualMemoryTest.h"

#include <stddef.h>

static const char *firmware_kind_to_string(FirmwareKind kind) {
    switch (kind) {
        case FIRMWARE_UEFI_64:
            return "UEFI 64-Bit";
        case FIRMWARE_UEFI_32:
            return "UEFI 32-Bit";
        case FIRMWARE_BIOS:
            return "Legacy BIOS";
        default:
            return "Unknown";
    }
}

void kernel_main(const BootInformation *boot_info) {
    bool serial_loopback_ok = serial_initialize();

    if (boot_info == NULL) {
        KERNEL_PANIC("Null BootInformation Pointer Passed To kernel_main");
    }

    boot_console_init(boot_info);

    serial_write_line("========================================");
    serial_write_line("     DOS - DURGONIX OPERATING SYSTEM");
    serial_write_line("                 VERSION 1");
    serial_write_line("========================================");
    serial_write_line("[DOS] Kernel Entry Reached");

    if (serial_loopback_ok) {
        serial_write_line("[DOS] Serial Console Initialized (COM1 115200 8N1, Loopback OK)");
    } else {
        serial_write_line("[DOS] Serial Console Initialized (COM1 115200 8N1, Loopback Unverified)");
    }

    serial_write_line("[DOS] Boot Protocol Data Received");

    serial_write_string("[DOS] Boot Protocol: ");
    serial_write_line((boot_info->boot_protocol_name[0] != '\0') ? boot_info->boot_protocol_name : "Unknown");

    serial_write_string("[DOS] Bootloader: ");
    serial_write_string((boot_info->bootloader_name[0] != '\0') ? boot_info->bootloader_name : "Unknown");
    serial_write_string(" ");
    serial_write_line((boot_info->bootloader_version[0] != '\0') ? boot_info->bootloader_version : "");

    serial_write_string("[DOS] Firmware: ");
    serial_write_line(firmware_kind_to_string(boot_info->firmware_kind));

    if (boot_info->has_hhdm) {
        serial_write_string("[DOS] HHDM Offset: ");
        serial_write_hex_u64(boot_info->hhdm_offset);
        serial_write_line("");
    }

    if (boot_info->has_memory_map) {
        uint64_t usable_mib = boot_info->usable_memory_bytes / (1024ULL * 1024ULL);
        serial_write_string("[DOS] Memory Map Entries: ");
        serial_write_dec_u64(boot_info->memory_map_entry_count);
        serial_write_string(" (Usable: ");
        serial_write_dec_u64(usable_mib);
        serial_write_line(" MiB)");
    }

    if (boot_info->has_framebuffer) {
        serial_write_string("[DOS] Framebuffer: ");
        serial_write_dec_u64(boot_info->framebuffer_width);
        serial_write_string("x");
        serial_write_dec_u64(boot_info->framebuffer_height);
        serial_write_string(" @ ");
        serial_write_dec_u64((uint64_t)boot_info->framebuffer_bpp);
        serial_write_line(" bpp");
    }

    gdt_initialize();
    serial_write_string("[DOS] GDT And TSS Loaded (CS=");
    serial_write_hex_u64((uint64_t)cpu_read_cs());
    serial_write_string(", SS=");
    serial_write_hex_u64((uint64_t)cpu_read_ss());
    serial_write_line(")");

    pic_initialize();
    idt_initialize();
    serial_write_line("[DOS] IDT Loaded (256 Entries, PIC IRQs Remapped 32..47)");

    CpuFeatures cpu_features;
    cpuid_detect_features(&cpu_features);
    cpuid_log_features(&cpu_features);

#ifdef DOS_TEST_FAULT_UD
    serial_write_line("[DOS TEST] Triggering Deliberate #UD Exception...");
    __asm__ volatile("ud2");
    serial_write_line("[DOS TEST] ERROR: Execution Continued After #UD");
#endif

    pmm_log_memory_map(boot_info);
    pmm_initialize(boot_info);
    pmm_log_statistics();
    pmm_run_self_tests(boot_info);
    pmm_log_statistics();

    vmm_initialize(boot_info);
    vmm_run_self_tests();

#ifdef DOS_TEST_FAULT_PF
    serial_write_line("[DOS TEST] Triggering Deliberate #PF Exception...");
    volatile uint64_t *unmapped_ptr = (volatile uint64_t *)0x0000000060000000ULL;
    *unmapped_ptr = 0x444F53ULL;
    serial_write_line("[DOS TEST] ERROR: Execution Continued After #PF");
#endif

    heap_initialize();
    heap_run_self_tests();
    heap_log_statistics();

    driver_registry_initialize();
    (void)serial_driver_init();

    timer_initialize(TIMER_FREQUENCY_HZ);
    scheduler_initialize();
    scheduler_run_self_tests();

    (void)framebuffer_driver_init(boot_info);
    input_event_initialize();
    (void)keyboard_driver_init();
    (void)ps2_mouse_driver_init();
    (void)pci_driver_init();
    pci_log_devices();

    block_device_registry_init();
    (void)ahci_driver_init();
    net_device_registry_init();
    (void)rtc_driver_init();
    (void)e1000_driver_init();
    driver_registry_log_summary();

    drivers_run_self_tests();
    network_run_self_tests();
    filesystem_run_self_tests();

    syscall_initialize();
    user_mode_run_self_tests();

    /* Stop Mirroring Serial Logs To VRAM Once Graphical Desktop Takes Control. */
    boot_console_set_enabled(false);

    if (framebuffer_is_available()) {
        serial_write_line("[DOS] Launching Graphical OS Desktop (/System/Desktop.elf)");
        UserProcessResult desktop_res = user_process_run_from_vfs("/System/Desktop.elf", 199ULL);
        if (!desktop_res.launched) {
            serial_write_line("[DOS] Warning: /System/Desktop.elf Unavailable; Falling Back To Serial Shell");
        } else if (desktop_res.terminated_by_fault) {
            serial_write_string("[DOS] Graphical Desktop Terminated By CPU Fault Vector=");
            serial_write_dec_u64(desktop_res.fault_vector);
            serial_write_line("");
        } else {
            serial_write_string("[DOS] Graphical Desktop Exited Cleanly (Code=");
            serial_write_dec_u64((uint64_t)desktop_res.exit_code);
            serial_write_line(")");
        }
    }

    serial_write_line("[DOS] Launching User-Space Shell (/System/Shell.elf)");
    UserProcessResult shell_res = user_process_run_from_vfs("/System/Shell.elf", 200ULL);
    if (!shell_res.launched) {
        KERNEL_PANIC("Failed To Launch User-Space Shell (/System/Shell.elf)");
    }

    if (shell_res.terminated_by_fault) {
        serial_write_string("[DOS] User-Space Shell Terminated By CPU Fault Vector=");
        serial_write_dec_u64(shell_res.fault_vector);
        serial_write_line("");
    } else {
        serial_write_string("[DOS] User-Space Shell Exited Cleanly (Code=");
        serial_write_dec_u64((uint64_t)shell_res.exit_code);
        serial_write_line(")");
    }

    serial_write_line("[DOS] Milestone 13 Custom Bootloader And Installation Initialized");
    serial_write_line("[DOS] Idle Halt Loop Entered");
    cpu_halt_forever();
}
