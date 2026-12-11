#include "DosUserRuntime.h"

int64_t user_main(void) {
    DosMemInfo mi;
    DosNetInfo ni;
    DosRtcTime rt;
    user_memzero(&mi, sizeof(mi));
    user_memzero(&ni, sizeof(ni));
    user_memzero(&rt, sizeof(rt));

    (void)dos_meminfo(&mi);
    (void)dos_net_info(&ni);
    (void)dos_rtc_time(&rt);

    uint64_t total_mib = (mi.total_frames * mi.page_size_bytes) / (1024ULL * 1024ULL);
    uint64_t free_mib = (mi.free_frames * mi.page_size_bytes) / (1024ULL * 1024ULL);
    uint64_t heap_used_kib = mi.heap_used_bytes / 1024ULL;
    uint64_t heap_total_kib = mi.heap_total_bytes / 1024ULL;
    uint64_t up_sec = mi.uptime_ms / 1000ULL;

    user_println("=== Durgonix Operating System V1.0 ===");
    user_println("Architecture : x86_64 UEFI Higher-Half");
    user_println("Filesystem   : DFS V1 (Custom Read-Write)");
    (void)user_print("Syscall ABI  : V");
    user_print_dec((uint64_t)dos_abi_version());
    (void)user_print("  Process PID=");
    user_print_dec((uint64_t)dos_getpid());
    user_putc('\n');

    (void)user_print("Memory       : ");
    user_print_dec(free_mib);
    (void)user_print(" MiB Free / ");
    user_print_dec(total_mib);
    (void)user_print(" MiB Total  (Heap ");
    user_print_dec(heap_used_kib);
    (void)user_print("/");
    user_print_dec(heap_total_kib);
    user_println(" KiB)");

    (void)user_print("Uptime       : ");
    user_print_dec(up_sec);
    user_println(" Seconds");

    (void)user_print("Network IPv4 : ");
    user_print_ipv4(ni.local_ip);
    (void)user_print("  Link=");
    user_println(ni.link_up ? "UP" : "DOWN");

    (void)user_print("UTC Clock    : ");
    user_print_dec(rt.year);
    user_putc('-');
    if (rt.month < 10U) { user_putc('0'); }
    user_print_dec(rt.month);
    user_putc('-');
    if (rt.day < 10U) { user_putc('0'); }
    user_print_dec(rt.day);
    user_putc(' ');
    if (rt.hour < 10U) { user_putc('0'); }
    user_print_dec(rt.hour);
    user_putc(':');
    if (rt.minute < 10U) { user_putc('0'); }
    user_print_dec(rt.minute);
    user_putc(':');
    if (rt.second < 10U) { user_putc('0'); }
    user_print_dec(rt.second);
    user_println(" UTC");
    return 0;
}
