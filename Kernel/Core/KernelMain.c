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
#include "FreestandingRuntime.h"
#include "Gdt.h"
#include "Idt.h"
#include "InputEvent.h"
#include "KernelHeap.h"
#include "KernelHeapTest.h"
#include "Keyboard.h"
#include "NetByteOrder.h"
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
#include "Udp.h"
#include "UserModeTest.h"
#include "UserProcess.h"
#include "Vfs.h"
#include "VirtualMemoryManager.h"

#if defined(DOS_ENABLE_STRESS_TESTS) || defined(DOS_ENABLE_BENCHMARKS)
static inline uint64_t read_tsc_serialized(void) {
    uint32_t lo = 0U, hi = 0U;
    __asm__ volatile("lfence\n\trdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32U) | (uint64_t)lo;
}
#endif

#ifdef DOS_ENABLE_STRESS_TESTS
static void run_kernel_stress_suite(void) {
    PhysicalMemoryStatistics pmm_before;
    pmm_get_statistics(&pmm_before);

    /* 1. Randomized Pseudo-PRNG Heap Churn (1000 Cycles). */
    void *slots[32];
    memzero(slots, sizeof(slots));
    uint32_t rng = 0x12345678U;
    for (uint32_t iter = 0U; iter < 1000U; iter++) {
        rng = (rng * 1664525U) + 1013904223U;
        uint32_t idx = rng & 31U;
        if (slots[idx] != NULL) {
            kfree(slots[idx]);
            slots[idx] = NULL;
        } else {
            size_t sz = (size_t)(((rng >> 8U) & 0x3FFU) + 16U);
            slots[idx] = kmalloc(sz);
            if (slots[idx] == NULL) {
                KERNEL_PANIC("Heap Stress Allocation Failed");
            }
            memset(slots[idx], (int)(idx & 0xFFU), sz);
        }
    }
    for (uint32_t idx = 0U; idx < 32U; idx++) {
        if (slots[idx] != NULL) {
            kfree(slots[idx]);
        }
    }
    if (!heap_verify_integrity()) {
        KERNEL_PANIC("Heap Integrity Check Failed After Stress Churn");
    }

    /* 2. Repeated Ring 3 Process Lifecycle Frame Conservation (10 Cycles). */
    for (uint64_t run = 0ULL; run < 10ULL; run++) {
        UserProcessResult res = user_process_run_from_vfs("/System/HelloUser.elf", 500ULL + run);
        if (!res.launched || res.terminated_by_fault || res.exit_code != 42LL) {
            KERNEL_PANIC("Stress Exec Cycle Failed");
        }
    }

    /* 3. UDP Queue Saturation Integrity (Oldest 4 Preserved, Excess Dropped). */
    if (!udp_bind(55555U)) {
        KERNEL_PANIC("Stress Test Failed To Bind Ephemeral UDP Port");
    }
    for (uint8_t tag = 0U; tag < 8U; tag++) {
        uint8_t pkt[12];
        memzero(pkt, sizeof(pkt));
        pkt[0] = (uint8_t)((40000U >> 8U) & 0xFFU);
        pkt[1] = (uint8_t)(40000U & 0xFFU);
        pkt[2] = (uint8_t)((55555U >> 8U) & 0xFFU);
        pkt[3] = (uint8_t)(55555U & 0xFFU);
        pkt[4] = 0U;
        pkt[5] = 12U;
        pkt[8] = (uint8_t)('A' + tag);
        pkt[9] = 'O';
        pkt[10] = 'K';
        pkt[11] = '\0';
        udp_handle_packet(0x0A000202U, 0x0A00020FU, pkt, sizeof(pkt));
    }
    for (uint8_t expected_idx = 0U; expected_idx < 4U; expected_idx++) {
        char rx[8];
        memzero(rx, sizeof(rx));
        int64_t got = udp_recv(55555U, rx, sizeof(rx), NULL, NULL, 0ULL);
        if (got != 4LL || rx[0] != (char)('A' + expected_idx)) {
            KERNEL_PANIC("UDP Ring Saturation Overwrote Unread Datagram");
        }
    }
    char extra_rx[8];
    if (udp_recv(55555U, extra_rx, sizeof(extra_rx), NULL, NULL, 0ULL) >= 0LL) {
        KERNEL_PANIC("UDP Queue Reported Unexpected Extra Datagram After Drain");
    }
    udp_unbind(55555U);

    PhysicalMemoryStatistics pmm_after;
    pmm_get_statistics(&pmm_after);
    if (pmm_after.allocated_frames != pmm_before.allocated_frames) {
        KERNEL_PANIC("PMM Frame Leak Detected Across Stress Suite");
    }
    serial_write_line("[DOS STRESS TEST] PASS: Verified Heap Churn, Frame Conservation, And UDP Queue Integrity");
}
#endif

#ifdef DOS_ENABLE_BENCHMARKS
static void log_bench_line(const char *label, uint64_t total_cycles, uint64_t iters, uint64_t tsc_per_us) {
    uint64_t cycles_per_op = (iters > 0ULL) ? (total_cycles / iters) : 0ULL;
    uint64_t ns_per_op = (tsc_per_us > 0ULL) ? ((cycles_per_op * 1000ULL) / tsc_per_us) : 0ULL;
    serial_write_string("[DOS BENCH] ");
    serial_write_string(label);
    serial_write_string(": Cycles/Op=");
    serial_write_dec_u64(cycles_per_op);
    serial_write_string(" EstNs/Op=");
    serial_write_dec_u64(ns_per_op);
    serial_write_string(" (Iters=");
    serial_write_dec_u64(iters);
    serial_write_line(")");
}

static void run_kernel_micro_benchmarks(void) {
    uint64_t saved_rflags = cpu_save_and_disable_interrupts();
    cpu_enable_interrupts();
    uint64_t t_start = timer_get_ticks();
    uint64_t c0 = read_tsc_serialized();
    while (timer_get_ticks() < (t_start + 10ULL)) {
        cpu_halt_once();
    }
    uint64_t c1 = read_tsc_serialized();
    cpu_restore_interrupts(saved_rflags);
    uint64_t dt_ms = ((timer_get_ticks() - t_start) * 1000ULL) / (uint64_t)timer_get_frequency_hz();
    uint64_t tsc_per_us = (dt_ms > 0ULL) ? ((c1 - c0) / (dt_ms * 1000ULL)) : 2000ULL;
    if (tsc_per_us == 0ULL) {
        tsc_per_us = 1ULL;
    }

    serial_write_string("[DOS BENCH] Calibrated TSC: ");
    serial_write_dec_u64(tsc_per_us);
    serial_write_line(" Cycles/us");

    /* 1. PMM Alloc+Free */
    uint64_t s = read_tsc_serialized();
    for (uint64_t i = 0ULL; i < 500ULL; i++) {
        uint64_t f = pmm_allocate_frame();
        if (f != 0ULL) {
            (void)pmm_free_frame(f);
        }
    }
    log_bench_line("PMM Alloc+Free", read_tsc_serialized() - s, 500ULL, tsc_per_us);

    /* 2. Heap kmalloc(256)+kfree */
    s = read_tsc_serialized();
    for (uint64_t i = 0ULL; i < 500ULL; i++) {
        void *p = kmalloc(256U);
        kfree(p);
    }
    log_bench_line("Heap kmalloc(256)+kfree", read_tsc_serialized() - s, 500ULL, tsc_per_us);

    /* 3. VMM Map+Unmap */
    AddressSpace bspace;
    if (vmm_create_address_space(&bspace)) {
        uint64_t frame = pmm_allocate_frame();
        if (frame != 0ULL) {
            s = read_tsc_serialized();
            for (uint64_t i = 0ULL; i < 500ULL; i++) {
                (void)vmm_map_page(&bspace, 0x0000000010000000ULL, frame, VMM_FLAG_USER | VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE);
                (void)vmm_unmap_page(&bspace, 0x0000000010000000ULL, NULL);
            }
            log_bench_line("VMM Map+Unmap", read_tsc_serialized() - s, 500ULL, tsc_per_us);
            (void)pmm_free_frame(frame);
        }
        vmm_destroy_address_space(&bspace);
    }

    /* 4. VFS Stat Lookup */
    VfsNodeInfo st;
    s = read_tsc_serialized();
    for (uint64_t i = 0ULL; i < 100ULL; i++) {
        (void)vfs_stat("/System/Shell.elf", &st);
    }
    log_bench_line("VFS stat(/System/Shell.elf)", read_tsc_serialized() - s, 100ULL, tsc_per_us);

    /* 5. Scheduler Yield Cost */
    s = read_tsc_serialized();
    for (uint64_t i = 0ULL; i < 500ULL; i++) {
        scheduler_yield();
    }
    log_bench_line("Scheduler Yield", read_tsc_serialized() - s, 500ULL, tsc_per_us);

    serial_write_line("[DOS BENCH] PASS: Calibrated Kernel Micro-Benchmarks Complete");
}
#endif
#include "VirtualMemoryTest.h"
#include "AcpiPower.h"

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
    acpi_power_initialize(boot_info);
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

#ifdef DOS_ENABLE_STRESS_TESTS
    run_kernel_stress_suite();
#endif

#ifdef DOS_ENABLE_BENCHMARKS
    run_kernel_micro_benchmarks();
#endif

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
