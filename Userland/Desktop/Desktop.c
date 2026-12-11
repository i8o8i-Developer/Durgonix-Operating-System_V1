#include "DosFont8x8.h"
#include "DosGfx.h"
#include "DosUserRuntime.h"

#define WM_WINDOW_COUNT     3U
#define WM_TITLEBAR_HEIGHT  28
#define TOP_BAR_HEIGHT      34
#define DOCK_BAR_HEIGHT     48
#define DOCK_ITEM_COUNT     4U

#define TERM_ROWS           34U
#define TERM_COLS           84U
#define TERM_INPUT_MAX      120U
#define TERM_CWD_MAX        128U
#define CURSOR_W            12
#define CURSOR_H            16

#define SYSMON_HISTORY_LEN  32U

#define ANIM_STAGE_W        420
#define ANIM_STAGE_H        260

typedef struct WmWindow {
    uint32_t id;
    const char *title;
    bool open;
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} WmWindow;

typedef struct DockButton {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    const char *label;
} DockButton;

typedef struct DesktopState {
    DosGfxSurface gfx;
    WmWindow windows[WM_WINDOW_COUNT];
    uint32_t z_order[WM_WINDOW_COUNT];
    uint32_t active_window;
    DockButton dock[DOCK_ITEM_COUNT];

    /* Interactive Mouse Cursor With Patch Restoration For Flicker-Free Movement. */
    int32_t cursor_x;
    int32_t cursor_y;
    bool cursor_saved;
    uint32_t cursor_patch[CURSOR_W * CURSOR_H];
    int32_t dragging_window;
    int32_t drag_off_x;
    int32_t drag_off_y;

    /* Built-In Graphical Terminal State. */
    char term_cwd[TERM_CWD_MAX];
    char term_lines[TERM_ROWS][TERM_COLS + 1U];
    uint32_t term_count;
    char term_input[TERM_INPUT_MAX];
    size_t term_input_len;

    /* Redesigned Live Telemetry & History For System Monitor. */
    uint8_t heap_hist[SYSMON_HISTORY_LEN];
    uint8_t ram_hist[SYSMON_HISTORY_LEN];
    uint32_t hist_count;
    uint64_t last_sample_ms;
    DosMemInfo last_mem;
    DosNetInfo last_net;

    /* DFS V1 Explorer State. */
    char explorer_dir[TERM_CWD_MAX];
    char last_file_status[72];

    uint32_t routed_events;
    uint32_t terminal_commands;
} DesktopState;

static DesktopState g_desktop;
static uint32_t g_anim_buf[ANIM_STAGE_W * ANIM_STAGE_H];

static void u64_to_dec(uint64_t val, char *buf, size_t cap) {
    char tmp[24];
    size_t n = 0U;
    if (val == 0ULL) {
        tmp[n++] = '0';
    } else {
        while (val > 0ULL && n < sizeof(tmp)) {
            tmp[n++] = (char)('0' + (val % 10ULL));
            val /= 10ULL;
        }
    }
    size_t out = 0U;
    while (n > 0U && (out + 1U) < cap) {
        buf[out++] = tmp[--n];
    }
    buf[out] = '\0';
}

static void u64_to_dec2(uint64_t val, char *buf, size_t cap) {
    if (cap < 3U) {
        if (cap > 0U) {
            buf[0] = '\0';
        }
        return;
    }
    if (val < 10ULL) {
        buf[0] = '0';
        buf[1] = (char)('0' + val);
        buf[2] = '\0';
        return;
    }
    u64_to_dec(val, buf, cap);
}

static void u8_to_hex2(uint8_t val, char *buf, size_t cap) {
    static const char HEX[] = "0123456789ABCDEF";
    if (cap < 3U) {
        return;
    }
    buf[0] = HEX[(val >> 4U) & 0x0FU];
    buf[1] = HEX[val & 0x0FU];
    buf[2] = '\0';
}

static void i64_to_dec(int64_t val, char *buf, size_t cap) {
    if (cap == 0U) {
        return;
    }
    if (val < 0LL) {
        buf[0] = '-';
        u64_to_dec((uint64_t)(-(val + 1LL)) + 1ULL, buf + 1, cap - 1U);
    } else {
        u64_to_dec((uint64_t)val, buf, cap);
    }
}

static void str_append(char *dst, size_t cap, const char *src) {
    size_t len = user_strlen(dst);
    size_t idx = 0U;
    while (src[idx] != '\0' && (len + 1U) < cap) {
        dst[len++] = src[idx++];
    }
    dst[len] = '\0';
}

static void ipv4_to_str(uint32_t ip, char *buf, size_t cap) {
    buf[0] = '\0';
    char part[8];
    u64_to_dec((ip >> 24U) & 0xFFU, part, sizeof(part));
    str_append(buf, cap, part);
    str_append(buf, cap, ".");
    u64_to_dec((ip >> 16U) & 0xFFU, part, sizeof(part));
    str_append(buf, cap, part);
    str_append(buf, cap, ".");
    u64_to_dec((ip >> 8U) & 0xFFU, part, sizeof(part));
    str_append(buf, cap, part);
    str_append(buf, cap, ".");
    u64_to_dec(ip & 0xFFU, part, sizeof(part));
    str_append(buf, cap, part);
}

static void mac_to_str(const uint8_t mac[6], char *buf, size_t cap) {
    buf[0] = '\0';
    char hx[4];
    for (uint32_t m = 0U; m < 6U; m++) {
        u8_to_hex2(mac[m], hx, sizeof(hx));
        str_append(buf, cap, hx);
        if (m < 5U) {
            str_append(buf, cap, ":");
        }
    }
}

static bool point_in_rect(int32_t px, int32_t py, int32_t rx, int32_t ry, int32_t rw, int32_t rh) {
    return (px >= rx && px < (rx + rw) && py >= ry && py < (ry + rh));
}

static void resolve_vfs_path(const char *cwd, const char *input, char *out, size_t cap) {
    if (cap == 0U) {
        return;
    }
    if (input == NULL || input[0] == '\0' || user_strcmp(input, ".") == 0) {
        (void)user_strcpy_bounded(out, cwd, cap);
        return;
    }
    if (user_strcmp(input, "..") == 0) {
        (void)user_strcpy_bounded(out, cwd, cap);
        size_t len = user_strlen(out);
        while (len > 1U && out[len - 1U] != '/') {
            len--;
        }
        if (len > 1U && out[len - 1U] == '/') {
            len--;
        }
        out[len] = '\0';
        if (out[0] == '\0') {
            (void)user_strcpy_bounded(out, "/", cap);
        }
        return;
    }

    char raw[TERM_CWD_MAX];
    raw[0] = '\0';
    if (input[0] == '/') {
        (void)user_strcpy_bounded(raw, input, sizeof(raw));
    } else {
        (void)user_strcpy_bounded(raw, cwd, sizeof(raw));
        if (user_strcmp(raw, "/") != 0) {
            str_append(raw, sizeof(raw), "/");
        }
        str_append(raw, sizeof(raw), input);
    }

    size_t rlen = user_strlen(raw);
    while (rlen > 1U && raw[rlen - 1U] == '/') {
        raw[--rlen] = '\0';
    }
    (void)user_strcpy_bounded(out, raw, cap);
}

/* -------------------- Flicker-Free Cursor Sprite -------------------- */

static void cursor_restore(DesktopState *st) {
    if (!st->cursor_saved) {
        return;
    }
    for (int32_t dy = 0; dy < CURSOR_H; dy++) {
        for (int32_t dx = 0; dx < CURSOR_W; dx++) {
            gfx_put_pixel(&st->gfx,
                          st->cursor_x + dx,
                          st->cursor_y + dy,
                          st->cursor_patch[(dy * CURSOR_W) + dx]);
        }
    }
    st->cursor_saved = false;
}

static void cursor_draw(DesktopState *st) {
    static const uint8_t ARROW[CURSOR_H][CURSOR_W] = {
        {1,0,0,0,0,0,0,0,0,0,0,0},
        {1,1,0,0,0,0,0,0,0,0,0,0},
        {1,2,1,0,0,0,0,0,0,0,0,0},
        {1,2,2,1,0,0,0,0,0,0,0,0},
        {1,2,2,2,1,0,0,0,0,0,0,0},
        {1,2,2,2,2,1,0,0,0,0,0,0},
        {1,2,2,2,2,2,1,0,0,0,0,0},
        {1,2,2,2,2,2,2,1,0,0,0,0},
        {1,2,2,2,2,2,2,2,1,0,0,0},
        {1,2,2,2,2,2,1,1,1,1,0,0},
        {1,2,2,1,2,2,1,0,0,0,0,0},
        {1,2,1,0,1,2,2,1,0,0,0,0},
        {1,1,0,0,1,2,2,1,0,0,0,0},
        {0,0,0,0,0,1,2,1,0,0,0,0},
        {0,0,0,0,0,1,1,0,0,0,0,0},
        {0,0,0,0,0,0,0,0,0,0,0,0}
    };
    uint32_t border = gfx_rgb(&st->gfx, 12U, 16U, 24U);
    uint32_t fill = gfx_rgb(&st->gfx, 248U, 250U, 255U);

    for (int32_t dy = 0; dy < CURSOR_H; dy++) {
        for (int32_t dx = 0; dx < CURSOR_W; dx++) {
            st->cursor_patch[(dy * CURSOR_W) + dx] = gfx_get_pixel(&st->gfx,
                                                                   st->cursor_x + dx,
                                                                   st->cursor_y + dy);
            uint8_t px_type = ARROW[dy][dx];
            if (px_type == 1U) {
                gfx_put_pixel(&st->gfx, st->cursor_x + dx, st->cursor_y + dy, border);
            } else if (px_type == 2U) {
                gfx_put_pixel(&st->gfx, st->cursor_x + dx, st->cursor_y + dy, fill);
            }
        }
    }
    st->cursor_saved = true;
}

/* -------------------- Telemetry Sampling For System Monitor -------------------- */

static void sysmon_sample(DesktopState *st, bool force) {
    DosMemInfo mi;
    user_memzero(&mi, sizeof(mi));
    if (dos_meminfo(&mi) != SYSCALL_OK) {
        return;
    }

    if (!force && st->hist_count > 0U && mi.uptime_ms < st->last_sample_ms + 900ULL) {
        return;
    }

    DosNetInfo ni;
    user_memzero(&ni, sizeof(ni));
    (void)dos_net_info(&ni);

    st->last_mem = mi;
    st->last_net = ni;
    st->last_sample_ms = mi.uptime_ms;

    uint64_t heap_pct = 0ULL;
    if (mi.heap_total_bytes > 0ULL) {
        heap_pct = (mi.heap_used_bytes * 100ULL) / mi.heap_total_bytes;
    }
    if (heap_pct > 100ULL) {
        heap_pct = 100ULL;
    }

    uint64_t ram_pct = 0ULL;
    if (mi.total_frames > 0ULL) {
        uint64_t used_frames = mi.total_frames - mi.free_frames;
        ram_pct = (used_frames * 100ULL) / mi.total_frames;
    }
    if (ram_pct > 100ULL) {
        ram_pct = 100ULL;
    }

    if (st->hist_count < SYSMON_HISTORY_LEN) {
        st->heap_hist[st->hist_count] = (uint8_t)heap_pct;
        st->ram_hist[st->hist_count] = (uint8_t)ram_pct;
        st->hist_count++;
    } else {
        for (uint32_t k = 1U; k < SYSMON_HISTORY_LEN; k++) {
            st->heap_hist[k - 1U] = st->heap_hist[k];
            st->ram_hist[k - 1U] = st->ram_hist[k];
        }
        st->heap_hist[SYSMON_HISTORY_LEN - 1U] = (uint8_t)heap_pct;
        st->ram_hist[SYSMON_HISTORY_LEN - 1U] = (uint8_t)ram_pct;
    }
}

/* -------------------- Graphical Terminal Helpers -------------------- */

static void term_push_line(DesktopState *st, const char *text) {
    if (st->term_count < TERM_ROWS) {
        (void)user_strcpy_bounded(st->term_lines[st->term_count++], text, TERM_COLS + 1U);
        return;
    }
    for (uint32_t row = 1U; row < TERM_ROWS; row++) {
        user_memcpy(st->term_lines[row - 1U], st->term_lines[row], TERM_COLS + 1U);
    }
    (void)user_strcpy_bounded(st->term_lines[TERM_ROWS - 1U], text, TERM_COLS + 1U);
}

static void term_push_multiline(DesktopState *st, const char *text) {
    char line[TERM_COLS + 1U];
    size_t pos = 0U;
    for (size_t idx = 0U; text[idx] != '\0'; idx++) {
        char ch = text[idx];
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            line[pos] = '\0';
            term_push_line(st, line);
            pos = 0U;
            continue;
        }
        if (pos < TERM_COLS) {
            line[pos++] = ch;
        }
        if (pos == TERM_COLS) {
            line[pos] = '\0';
            term_push_line(st, line);
            pos = 0U;
        }
    }
    if (pos > 0U) {
        line[pos] = '\0';
        term_push_line(st, line);
    }
}

static const char *skip_ws(const char *str) {
    while (*str == ' ' || *str == '\t') {
        str++;
    }
    return str;
}

static void build_prompt_string(const DesktopState *st, char *out, size_t cap) {
    (void)user_strcpy_bounded(out, "dos@durgonix:", cap);
    str_append(out, cap, st->term_cwd);
    str_append(out, cap, "$ ");
}

static void term_exec_command(DesktopState *st, bool *out_internal_shell_exit) {
    char cmd_copy[TERM_INPUT_MAX];
    (void)user_strcpy_bounded(cmd_copy, st->term_input, sizeof(cmd_copy));

    char prompt_echo[TERM_COLS + 1U];
    build_prompt_string(st, prompt_echo, sizeof(prompt_echo));
    str_append(prompt_echo, sizeof(prompt_echo), cmd_copy);
    term_push_line(st, prompt_echo);

    st->term_input_len = 0U;
    st->term_input[0] = '\0';

    char *start = (char *)(uintptr_t)skip_ws(cmd_copy);
    size_t slen = user_strlen(start);
    while (slen > 0U && (start[slen - 1U] == ' ' || start[slen - 1U] == '\t')) {
        start[--slen] = '\0';
    }
    if (start[0] == '\0') {
        return;
    }

    const char *arg = "";
    char *scan = start;
    while (*scan != '\0' && *scan != ' ' && *scan != '\t') {
        scan++;
    }
    if (*scan != '\0') {
        *scan = '\0';
        arg = skip_ws(scan + 1);
    }

    st->terminal_commands++;
    (void)user_print("[DOS DESKTOP] Terminal Command Executed: ");
    user_println(start);

    if (user_strcmp(start, "help") == 0) {
        term_push_line(st, "Built-In DOS Terminal Commands:");
        term_push_line(st, "  help        - List Supported Commands");
        term_push_line(st, "  clear       - Clear Terminal Screen");
        term_push_line(st, "  pwd         - Print Current Working Directory");
        term_push_line(st, "  cd <dir>    - Change Working Directory (e.g. cd System)");
        term_push_line(st, "  ls [path]   - List DFS V1 Directory Entries");
        term_push_line(st, "  cat <file>  - Print File From DFS V1 (e.g. cat Readme.txt)");
        term_push_line(st, "  run <elf>   - Execute ELF64 Binary & Print Stdout");
        term_push_line(st, "  meminfo     - Show Physical RAM, Kernel Heap, And Uptime");
        term_push_line(st, "  rtc         - Show CMOS UTC Date And Time");
        term_push_line(st, "  netinfo     - Show E1000E Link, IPv4, Gateway, MAC");
        term_push_line(st, "  ping <ip>   - Send ICMP Echo Request (e.g. ping 10.0.2.2)");
        term_push_line(st, "  echo <txt>  - Print Text To Terminal");
        term_push_line(st, "  pid         - Show Desktop Session Process ID");
        term_push_line(st, "  ver         - Display OS Architecture & ABI Version");
        term_push_line(st, "  exit        - Close Terminal Window (Click Dock To Reopen)");
        term_push_line(st, "  reboot      - Reboot Operating System Platform");
    } else if (user_strcmp(start, "clear") == 0) {
        st->term_count = 0U;
    } else if (user_strcmp(start, "pwd") == 0) {
        term_push_line(st, st->term_cwd);
    } else if (user_strcmp(start, "cd") == 0) {
        char target[TERM_CWD_MAX];
        resolve_vfs_path(st->term_cwd, (arg[0] != '\0') ? arg : "/", target, sizeof(target));
        DosDirEntry ents[2];
        user_memzero(ents, sizeof(ents));
        if (dos_fs_list(target, ents, 2U) >= 0LL) {
            (void)user_strcpy_bounded(st->term_cwd, target, sizeof(st->term_cwd));
        } else {
            term_push_line(st, "Error: Directory Not Found");
        }
    } else if (user_strcmp(start, "ver") == 0 || user_strcmp(start, "uname") == 0) {
        term_push_line(st, "Durgonix Operating System V1.0 (x86_64 UEFI, DFS V1, Syscall ABI 1)");
    } else if (user_strcmp(start, "meminfo") == 0) {
        sysmon_sample(st, true);
        const DosMemInfo *mi = &st->last_mem;
        char line[TERM_COLS + 1U];
        char num[24];
        (void)user_strcpy_bounded(line, "RAM Free=", sizeof(line));
        u64_to_dec((mi->free_frames * mi->page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
        str_append(line, sizeof(line), num);
        str_append(line, sizeof(line), " MiB / ");
        u64_to_dec((mi->total_frames * mi->page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
        str_append(line, sizeof(line), num);
        str_append(line, sizeof(line), " MiB  HeapUsed=");
        u64_to_dec(mi->heap_used_bytes, num, sizeof(num));
        str_append(line, sizeof(line), num);
        str_append(line, sizeof(line), " B  Ticks=");
        u64_to_dec(mi->uptime_ticks, num, sizeof(num));
        str_append(line, sizeof(line), num);
        term_push_line(st, line);
    } else if (user_strcmp(start, "rtc") == 0) {
        DosRtcTime rt;
        user_memzero(&rt, sizeof(rt));
        if (dos_rtc_time(&rt) == SYSCALL_OK) {
            char line[TERM_COLS + 1U];
            char num[12];
            (void)user_strcpy_bounded(line, "UTC Clock: ", sizeof(line));
            u64_to_dec(rt.year, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), "-");
            u64_to_dec2(rt.month, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), "-");
            u64_to_dec2(rt.day, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), " ");
            u64_to_dec2(rt.hour, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), ":");
            u64_to_dec2(rt.minute, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), ":");
            u64_to_dec2(rt.second, num, sizeof(num)); str_append(line, sizeof(line), num);
            term_push_line(st, line);
        }
    } else if (user_strcmp(start, "netinfo") == 0) {
        sysmon_sample(st, true);
        const DosNetInfo *ni = &st->last_net;
        char line[TERM_COLS + 1U];
        char ipb[24];
        (void)user_strcpy_bounded(line, ni->link_up ? "Link=UP  IP=" : "Link=DOWN  IP=", sizeof(line));
        ipv4_to_str(ni->local_ip, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
        str_append(line, sizeof(line), "  GW=");
        ipv4_to_str(ni->gateway_ip, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
        str_append(line, sizeof(line), "  TX=");
        u64_to_dec(ni->tx_packets, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
        str_append(line, sizeof(line), "  RX=");
        u64_to_dec(ni->rx_packets, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
        term_push_line(st, line);
    } else if (user_strcmp(start, "ping") == 0) {
        uint32_t tip = 0U;
        if (!user_parse_ipv4(arg, &tip)) {
            term_push_line(st, "Usage: ping <a.b.c.d>");
        } else {
            uint32_t rtt = 0U;
            if (dos_net_ping(tip, &rtt) == SYSCALL_OK) {
                char line[TERM_COLS + 1U];
                char buf[24];
                (void)user_strcpy_bounded(line, "Ping Reply From ", sizeof(line));
                ipv4_to_str(tip, buf, sizeof(buf)); str_append(line, sizeof(line), buf);
                str_append(line, sizeof(line), "  RTT=");
                u64_to_dec(rtt, buf, sizeof(buf)); str_append(line, sizeof(line), buf);
                str_append(line, sizeof(line), " ms");
                term_push_line(st, line);
            } else {
                term_push_line(st, "Error: Ping Timeout Or Network Unreachable");
            }
        }
    } else if (user_strcmp(start, "ls") == 0) {
        char target[TERM_CWD_MAX];
        resolve_vfs_path(st->term_cwd, arg, target, sizeof(target));
        DosDirEntry ents[12];
        user_memzero(ents, sizeof(ents));
        int64_t cnt = dos_fs_list(target, ents, 12U);
        if (cnt < 0LL) {
            term_push_line(st, "Error: Directory Not Found");
        } else {
            for (int64_t idx = 0LL; idx < cnt; idx++) {
                char line[TERM_COLS + 1U];
                (void)user_strcpy_bounded(line,
                    ents[idx].node_type == DOS_USER_NODE_DIR ? "  [DIR]  " : "  [FILE] ",
                    sizeof(line));
                str_append(line, sizeof(line), ents[idx].name);
                term_push_line(st, line);
            }
        }
    } else if (user_strcmp(start, "cat") == 0) {
        if (arg[0] == '\0') {
            term_push_line(st, "Usage: cat <path>");
        } else {
            char target[TERM_CWD_MAX];
            resolve_vfs_path(st->term_cwd, arg, target, sizeof(target));
            char fbuf[512];
            user_memzero(fbuf, sizeof(fbuf));
            int64_t got = dos_fs_read(target, fbuf, sizeof(fbuf) - 1U);
            if (got < 0LL) {
                term_push_line(st, "Error: Unable To Read File");
            } else {
                fbuf[(size_t)got] = '\0';
                term_push_multiline(st, fbuf);
            }
        }
    } else if (user_strcmp(start, "run") == 0) {
        if (arg[0] == '\0') {
            term_push_line(st, "Usage: run <elf_path>");
        } else {
            char target[TERM_CWD_MAX];
            resolve_vfs_path(st->term_cwd, arg, target, sizeof(target));
            DosProcessStatus st_run;
            user_memzero(&st_run, sizeof(st_run));
            int64_t exec_rc = dos_exec(target, &st_run);
            if (exec_rc != SYSCALL_OK || st_run.launched == 0U) {
                term_push_line(st, "Error: ELF64 Binary Not Found Or Invalid");
            } else {
                if (st_run.output_length > 0U) {
                    term_push_multiline(st, st_run.output);
                }
                char line[TERM_COLS + 1U];
                char num[24];
                if (st_run.terminated_by_fault != 0U) {
                    (void)user_strcpy_bounded(line, "[FAULT ISOLATED] Child Terminated Vector=", sizeof(line));
                    u64_to_dec(st_run.fault_vector, num, sizeof(num));
                    str_append(line, sizeof(line), num);
                    str_append(line, sizeof(line), " (OS Safe)");
                } else {
                    (void)user_strcpy_bounded(line, "[PROCESS] PID=", sizeof(line));
                    u64_to_dec(st_run.process_id, num, sizeof(num));
                    str_append(line, sizeof(line), num);
                    str_append(line, sizeof(line), " Exited Code=");
                    i64_to_dec(st_run.exit_code, num, sizeof(num));
                    str_append(line, sizeof(line), num);
                }
                term_push_line(st, line);
            }
        }
    } else if (user_strcmp(start, "echo") == 0) {
        term_push_line(st, arg);
    } else if (user_strcmp(start, "pid") == 0) {
        char line[TERM_COLS + 1U];
        char num[24];
        (void)user_strcpy_bounded(line, "Desktop Session PID=", sizeof(line));
        u64_to_dec((uint64_t)dos_getpid(), num, sizeof(num));
        str_append(line, sizeof(line), num);
        term_push_line(st, line);
    } else if (user_strcmp(start, "exit") == 0) {
        st->windows[0].open = false;
    } else if (user_strcmp(start, "tty-shell") == 0) {
        *out_internal_shell_exit = true;
    } else if (user_strcmp(start, "reboot") == 0) {
        dos_reboot();
    } else {
        char line[TERM_COLS + 1U];
        (void)user_strcpy_bounded(line, "Unknown Command: ", sizeof(line));
        str_append(line, sizeof(line), start);
        str_append(line, sizeof(line), " (Type 'help')");
        term_push_line(st, line);
    }
}

/* -------------------- Rendering Functions -------------------- */

static void draw_terminal_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[0];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    int32_t ix = win->x + 6;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 6;
    int32_t iw = win->w - 12;
    int32_t ih = win->h - WM_TITLEBAR_HEIGHT - 12;

    uint32_t term_bg = gfx_rgb(s, 10U, 15U, 22U);
    uint32_t text_fg = gfx_rgb(s, 214U, 228U, 244U);
    uint32_t err_fg = gfx_rgb(s, 248U, 130U, 130U);
    uint32_t ok_fg = gfx_rgb(s, 120U, 228U, 168U);
    uint32_t prompt_fg = gfx_rgb(s, 94U, 234U, 212U);
    uint32_t cursor_bg = gfx_rgb(s, 74U, 222U, 128U);

    gfx_fill_rect(s, ix, iy, iw, ih, term_bg);
    gfx_draw_rect(s, ix, iy, iw, ih, gfx_rgb(s, 40U, 56U, 80U));

    for (uint32_t row = 0U; row < st->term_count; row++) {
        const char *txt = st->term_lines[row];
        uint32_t fg = text_fg;
        if (user_strncmp(txt, "Error:", 6U) == 0 || user_strncmp(txt, "[FAULT", 6U) == 0) {
            fg = err_fg;
        } else if (user_strncmp(txt, "dos@durgonix:", 13U) == 0 || user_strncmp(txt, "[PROCESS]", 9U) == 0) {
            fg = ok_fg;
        }
        gfx_draw_text(s, ix + 8, iy + 8 + ((int32_t)row * 16), txt, fg, term_bg, false, 1);
    }

    char prompt_str[48];
    build_prompt_string(st, prompt_str, sizeof(prompt_str));
    int32_t py = iy + 8 + ((int32_t)st->term_count * 16);
    if (py + 12 < (iy + ih)) {
        gfx_draw_text(s, ix + 8, py, prompt_str, prompt_fg, term_bg, false, 1);
        int32_t input_x = ix + 8 + ((int32_t)user_strlen(prompt_str) * 8);
        gfx_draw_text(s, input_x, py, st->term_input, text_fg, term_bg, false, 1);
        int32_t caret_x = input_x + ((int32_t)st->term_input_len * 8);
        if (caret_x + 8 < (ix + iw)) {
            gfx_fill_rect(s, caret_x, py - 1, 7, 10, cursor_bg);
        }
    }
}

static void draw_sysmon_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[1];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    const DosMemInfo *mi = &st->last_mem;
    const DosNetInfo *ni = &st->last_net;

    int32_t ix = win->x + 12;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 6;
    int32_t iw = win->w - 24;

    uint32_t win_bg = gfx_rgb(s, 22U, 29U, 40U);
    uint32_t card_bg = gfx_rgb(s, 15U, 21U, 31U);
    uint32_t card_border = gfx_rgb(s, 42U, 56U, 78U);
    uint32_t track_bg = gfx_rgb(s, 30U, 41U, 59U);
    uint32_t chart_bg = gfx_rgb(s, 9U, 14U, 22U);

    uint32_t white = gfx_rgb(s, 241U, 245U, 249U);
    uint32_t muted = gfx_rgb(s, 148U, 163U, 184U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t indigo = gfx_rgb(s, 129U, 140U, 248U);
    uint32_t red_bg = gfx_rgb(s, 127U, 29U, 29U);
    uint32_t green_bg = gfx_rgb(s, 20U, 83U, 45U);

    gfx_fill_rect(s, win->x + 6, iy, win->w - 12, win->h - WM_TITLEBAR_HEIGHT - 6, win_bg);

    /* Top Telemetry Status Bar Inside System Monitor. */
    gfx_fill_rect(s, ix, iy + 5, 6, 6, green);
    gfx_draw_text(s, ix + 12, iy + 4, "LIVE KERNEL TELEMETRY", green, win_bg, false, 1);

    char up_buf[36];
    char num[24];
    uint64_t total_sec = mi->uptime_ms / 1000ULL;
    (void)user_strcpy_bounded(up_buf, "UP: ", sizeof(up_buf));
    u64_to_dec(total_sec / 60ULL, num, sizeof(num));
    str_append(up_buf, sizeof(up_buf), num);
    str_append(up_buf, sizeof(up_buf), "m ");
    u64_to_dec2(total_sec % 60ULL, num, sizeof(num));
    str_append(up_buf, sizeof(up_buf), num);
    str_append(up_buf, sizeof(up_buf), "s");
    gfx_draw_text(s, ix + iw - ((int32_t)user_strlen(up_buf) * 8), iy + 4, up_buf, cyan, win_bg, false, 1);

    /* Card 1: Physical Memory (PMM). */
    int32_t c1_y = iy + 22;
    int32_t c1_h = 68;
    gfx_fill_rect(s, ix, c1_y, iw, c1_h, card_bg);
    gfx_draw_rect(s, ix, c1_y, iw, c1_h, card_border);

    uint64_t total_mib = (mi->total_frames * mi->page_size_bytes) / (1024ULL * 1024ULL);
    uint64_t used_frames = (mi->total_frames >= mi->free_frames) ? (mi->total_frames - mi->free_frames) : 0ULL;
    uint64_t used_mib = (used_frames * mi->page_size_bytes) / (1024ULL * 1024ULL);
    uint64_t ram_pct = (mi->total_frames > 0ULL) ? ((used_frames * 100ULL) / mi->total_frames) : 0ULL;

    gfx_draw_text(s, ix + 10, c1_y + 8, "PHYSICAL MEMORY", muted, card_bg, false, 1);
    char ram_str[40];
    ram_str[0] = '\0';
    u64_to_dec(used_mib, num, sizeof(num)); str_append(ram_str, sizeof(ram_str), num);
    str_append(ram_str, sizeof(ram_str), "/");
    u64_to_dec(total_mib, num, sizeof(num)); str_append(ram_str, sizeof(ram_str), num);
    str_append(ram_str, sizeof(ram_str), " MiB (");
    u64_to_dec(ram_pct, num, sizeof(num)); str_append(ram_str, sizeof(ram_str), num);
    str_append(ram_str, sizeof(ram_str), "%)");
    gfx_draw_text(s, ix + iw - 10 - ((int32_t)user_strlen(ram_str) * 8), c1_y + 8, ram_str, white, card_bg, false, 1);

    int32_t bar_w = iw - 20;
    gfx_fill_rect(s, ix + 10, c1_y + 24, bar_w, 10, track_bg);
    if (mi->total_frames > 0ULL) {
        int32_t alloc_w = (int32_t)((mi->allocated_frames * (uint64_t)bar_w) / mi->total_frames);
        int32_t rsvd_w = (int32_t)((mi->reserved_frames * (uint64_t)bar_w) / mi->total_frames);
        if (alloc_w < 2 && mi->allocated_frames > 0ULL) {
            alloc_w = 2;
        }
        if (alloc_w + rsvd_w > bar_w) {
            rsvd_w = bar_w - alloc_w;
        }
        gfx_fill_rect(s, ix + 10, c1_y + 24, alloc_w, 10, cyan);
        gfx_fill_rect(s, ix + 10 + alloc_w, c1_y + 24, rsvd_w, 10, indigo);
    }
    gfx_draw_rect(s, ix + 10, c1_y + 24, bar_w, 10, card_border);

    char sub1[64];
    (void)user_strcpy_bounded(sub1, "Free:", sizeof(sub1));
    u64_to_dec(mi->free_frames, num, sizeof(num)); str_append(sub1, sizeof(sub1), num);
    str_append(sub1, sizeof(sub1), "  Alloc:");
    u64_to_dec(mi->allocated_frames, num, sizeof(num)); str_append(sub1, sizeof(sub1), num);
    str_append(sub1, sizeof(sub1), "  Rsvd:");
    u64_to_dec(mi->reserved_frames, num, sizeof(num)); str_append(sub1, sizeof(sub1), num);
    gfx_draw_text(s, ix + 10, c1_y + 44, sub1, muted, card_bg, false, 1);

    /* Card 2: Kernel Heap & Live Utilization History Graph. */
    int32_t c2_y = iy + 98;
    int32_t c2_h = 120;
    gfx_fill_rect(s, ix, c2_y, iw, c2_h, card_bg);
    gfx_draw_rect(s, ix, c2_y, iw, c2_h, card_border);

    uint64_t heap_used_kib = mi->heap_used_bytes / 1024ULL;
    uint64_t heap_tot_kib = mi->heap_total_bytes / 1024ULL;
    uint64_t heap_pct = (mi->heap_total_bytes > 0ULL) ? ((mi->heap_used_bytes * 100ULL) / mi->heap_total_bytes) : 0ULL;

    gfx_draw_text(s, ix + 10, c2_y + 8, "KERNEL HEAP", muted, card_bg, false, 1);
    char heap_str[40];
    heap_str[0] = '\0';
    u64_to_dec(heap_used_kib, num, sizeof(num)); str_append(heap_str, sizeof(heap_str), num);
    str_append(heap_str, sizeof(heap_str), "/");
    u64_to_dec(heap_tot_kib, num, sizeof(num)); str_append(heap_str, sizeof(heap_str), num);
    str_append(heap_str, sizeof(heap_str), " KiB (");
    u64_to_dec(heap_pct, num, sizeof(num)); str_append(heap_str, sizeof(heap_str), num);
    str_append(heap_str, sizeof(heap_str), "%)");
    gfx_draw_text(s, ix + iw - 10 - ((int32_t)user_strlen(heap_str) * 8), c2_y + 8, heap_str, green, card_bg, false, 1);

    gfx_fill_rect(s, ix + 10, c2_y + 23, bar_w, 8, track_bg);
    int32_t heap_w = (int32_t)((heap_pct * (uint64_t)bar_w) / 100ULL);
    if (heap_w < 2 && mi->heap_used_bytes > 0ULL) {
        heap_w = 2;
    }
    gfx_fill_rect(s, ix + 10, c2_y + 23, heap_w, 8, green);
    gfx_draw_rect(s, ix + 10, c2_y + 23, bar_w, 8, card_border);

    gfx_draw_text(s, ix + 10, c2_y + 38, "LIVE HEAP & RAM ACTIVITY HISTORY", muted, card_bg, false, 1);

    int32_t chart_x = ix + 10;
    int32_t chart_y = c2_y + 50;
    int32_t chart_w = bar_w;
    int32_t chart_h = 60;
    gfx_fill_rect(s, chart_x, chart_y, chart_w, chart_h, chart_bg);
    gfx_draw_line(s, chart_x, chart_y + (chart_h / 2), chart_x + chart_w - 1, chart_y + (chart_h / 2), gfx_rgb(s, 22U, 32U, 46U));
    gfx_draw_line(s, chart_x, chart_y + (chart_h / 4), chart_x + chart_w - 1, chart_y + (chart_h / 4), gfx_rgb(s, 18U, 26U, 38U));
    gfx_draw_rect(s, chart_x, chart_y, chart_w, chart_h, card_border);

    if (st->hist_count > 0U) {
        int32_t step_x = (chart_w - 12) / (int32_t)(SYSMON_HISTORY_LEN - 1U);
        int32_t base_y = chart_y + chart_h - 4;
        int32_t prev_hx = -1;
        int32_t prev_hy = -1;
        int32_t prev_ry = -1;

        for (uint32_t k = 0U; k < st->hist_count; k++) {
            int32_t px = chart_x + 6 + ((int32_t)k * step_x);
            int32_t hy = base_y - (((int32_t)st->heap_hist[k] * (chart_h - 10)) / 100);
            int32_t ry = base_y - (((int32_t)st->ram_hist[k] * (chart_h - 10)) / 100);
            gfx_fill_rect(s, px - 1, hy, 3, (base_y - hy) + 1, gfx_rgb(s, 20U, 82U, 64U));
            if (prev_hx >= 0) {
                gfx_draw_line(s, prev_hx, prev_ry, px, ry, cyan);
                gfx_draw_line(s, prev_hx, prev_hy, px, hy, green);
            }
            gfx_fill_rect(s, px - 1, hy - 1, 3, 3, green);
            prev_hx = px;
            prev_hy = hy;
            prev_ry = ry;
        }
    }

    /* Card 3: E1000E Network Interface. */
    int32_t c3_y = iy + 226;
    int32_t c3_h = 56;
    gfx_fill_rect(s, ix, c3_y, iw, c3_h, card_bg);
    gfx_draw_rect(s, ix, c3_y, iw, c3_h, card_border);

    gfx_draw_text(s, ix + 10, c3_y + 8, "NET: Intel E1000E (82574L)", muted, card_bg, false, 1);
    int32_t badge_w = 54;
    int32_t badge_x = ix + iw - 10 - badge_w;
    gfx_fill_rect(s, badge_x, c3_y + 5, badge_w, 15, ni->link_up ? green_bg : red_bg);
    gfx_draw_rect(s, badge_x, c3_y + 5, badge_w, 15, ni->link_up ? green : gfx_rgb(s, 248U, 113U, 113U));
    gfx_draw_text(s, badge_x + 11, c3_y + 9, ni->link_up ? "UP" : "DOWN", white, card_bg, false, 1);

    char ip_line[64];
    char ip_tmp[20];
    (void)user_strcpy_bounded(ip_line, "IP: ", sizeof(ip_line));
    ipv4_to_str(ni->local_ip, ip_tmp, sizeof(ip_tmp)); str_append(ip_line, sizeof(ip_line), ip_tmp);
    str_append(ip_line, sizeof(ip_line), "   GW: ");
    ipv4_to_str(ni->gateway_ip, ip_tmp, sizeof(ip_tmp)); str_append(ip_line, sizeof(ip_line), ip_tmp);
    gfx_draw_text(s, ix + 10, c3_y + 24, ip_line, white, card_bg, false, 1);

    char mac_line[64];
    char mac_tmp[24];
    (void)user_strcpy_bounded(mac_line, "MAC: ", sizeof(mac_line));
    mac_to_str(ni->mac, mac_tmp, sizeof(mac_tmp)); str_append(mac_line, sizeof(mac_line), mac_tmp);
    str_append(mac_line, sizeof(mac_line), "  TX:");
    u64_to_dec(ni->tx_packets, ip_tmp, sizeof(ip_tmp)); str_append(mac_line, sizeof(mac_line), ip_tmp);
    str_append(mac_line, sizeof(mac_line), " RX:");
    u64_to_dec(ni->rx_packets, ip_tmp, sizeof(ip_tmp)); str_append(mac_line, sizeof(mac_line), ip_tmp);
    gfx_draw_text(s, ix + 10, c3_y + 40, mac_line, cyan, card_bg, false, 1);

    /* Footer: Auto-Refresh Status + Refresh Button. */
    gfx_draw_text(s, ix, iy + 294, "Auto-Refresh: Active (1s)", muted, win_bg, false, 1);
    int32_t bx = win->x + win->w - 134;
    int32_t by = win->y + win->h - 36;
    gfx_fill_rect(s, bx, by, 120, 26, gfx_rgb(s, 37U, 99U, 235U));
    gfx_draw_rect(s, bx, by, 120, 26, cyan);
    gfx_draw_text(s, bx + 32, by + 9, "Refresh", white, win_bg, false, 1);
}

static void draw_files_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[2];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    int32_t ix = win->x + 12;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 8;
    int32_t iw = win->w - 24;

    uint32_t win_bg = gfx_rgb(s, 22U, 29U, 40U);
    uint32_t card_bg = gfx_rgb(s, 15U, 21U, 31U);
    uint32_t card_border = gfx_rgb(s, 42U, 56U, 78U);
    uint32_t fg = gfx_rgb(s, 226U, 232U, 240U);
    uint32_t gold = gfx_rgb(s, 250U, 204U, 96U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t white = gfx_rgb(s, 248U, 250U, 252U);

    bool is_sys = (user_strcmp(st->explorer_dir, "/System") == 0);
    gfx_fill_rect(s, win->x + 6, iy - 2, win->w - 12, win->h - WM_TITLEBAR_HEIGHT - 6, win_bg);

    /* Folder Switch Pills: [ / ]  [ /System ] */
    gfx_fill_rect(s, ix, iy, 54, 22, !is_sys ? gfx_rgb(s, 37U, 99U, 235U) : gfx_rgb(s, 30U, 41U, 59U));
    gfx_draw_rect(s, ix, iy, 54, 22, !is_sys ? cyan : card_border);
    gfx_draw_text(s, ix + 22, iy + 7, "/", white, win_bg, false, 1);

    gfx_fill_rect(s, ix + 62, iy, 88, 22, is_sys ? gfx_rgb(s, 37U, 99U, 235U) : gfx_rgb(s, 30U, 41U, 59U));
    gfx_draw_rect(s, ix + 62, iy, 88, 22, is_sys ? cyan : card_border);
    gfx_draw_text(s, ix + 78, iy + 7, "/System", white, win_bg, false, 1);

    gfx_draw_text(s, ix + 164, iy + 7, st->explorer_dir, gold, win_bg, false, 1);

    /* File Listing Box. */
    gfx_fill_rect(s, ix, iy + 28, iw, 132, card_bg);
    gfx_draw_rect(s, ix, iy + 28, iw, 132, card_border);

    DosDirEntry ents[8];
    user_memzero(ents, sizeof(ents));
    int64_t cnt = dos_fs_list(st->explorer_dir, ents, 8U);
    for (int64_t idx = 0LL; idx < cnt && idx < 6LL; idx++) {
        bool is_dir = (ents[idx].node_type == DOS_USER_NODE_DIR);
        int32_t row_y = iy + 36 + ((int32_t)idx * 20);
        gfx_draw_text(s, ix + 10, row_y, is_dir ? "[DIR] " : "[FILE]", is_dir ? gold : cyan, card_bg, false, 1);
        gfx_draw_text(s, ix + 66, row_y, ents[idx].name, fg, card_bg, false, 1);
    }

    gfx_draw_text(s, ix, iy + 168, st->last_file_status, gold, win_bg, false, 1);

    /* Bottom Explorer Actions. */
    int32_t b1_x = win->x + 12;
    int32_t b_y = win->y + win->h - 36;
    gfx_fill_rect(s, b1_x, b_y, 176, 26, gfx_rgb(s, 22U, 101U, 52U));
    gfx_draw_rect(s, b1_x, b_y, 176, 26, green);
    gfx_draw_text(s, b1_x + 16, b_y + 9, "Run HelloUser.elf", white, win_bg, false, 1);

    int32_t b2_x = b1_x + 186;
    gfx_fill_rect(s, b2_x, b_y, 152, 26, gfx_rgb(s, 30U, 58U, 138U));
    gfx_draw_rect(s, b2_x, b_y, 152, 26, cyan);
    gfx_draw_text(s, b2_x + 16, b_y + 9, "Read Readme.txt", white, win_bg, false, 1);
}

static void draw_window(DesktopState *st, uint32_t win_idx) {
    const WmWindow *win = &st->windows[win_idx];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    bool active = (win_idx == st->active_window);

    uint32_t bg = gfx_rgb(s, 22U, 29U, 40U);
    uint32_t title_bg = active ? gfx_rgb(s, 30U, 88U, 158U) : gfx_rgb(s, 42U, 51U, 66U);
    uint32_t border = active ? gfx_rgb(s, 96U, 175U, 250U) : gfx_rgb(s, 68U, 80U, 98U);

    gfx_fill_rect(s, win->x + 4, win->y + 4, win->w, win->h, gfx_rgb(s, 7U, 10U, 16U));
    gfx_fill_rect(s, win->x, win->y, win->w, win->h, bg);
    gfx_fill_rect(s, win->x, win->y, win->w, WM_TITLEBAR_HEIGHT, title_bg);
    gfx_draw_rect(s, win->x, win->y, win->w, win->h, border);
    gfx_draw_text(s, win->x + 12, win->y + 10, win->title, gfx_rgb(s, 248U, 250U, 252U), title_bg, false, 1);

    /* Close [X] Button On Top-Right Of Titlebar. */
    int32_t cx = win->x + win->w - 24;
    int32_t cy = win->y + 4;
    gfx_fill_rect(s, cx, cy, 20, 20, gfx_rgb(s, 186U, 58U, 66U));
    gfx_draw_text(s, cx + 6, cy + 6, "X", gfx_rgb(s, 255U, 255U, 255U), title_bg, false, 1);

    if (win_idx == 0U) {
        draw_terminal_interior(st);
    } else if (win_idx == 1U) {
        draw_sysmon_interior(st);
    } else {
        draw_files_interior(st);
    }
}

static void render_desktop_full(DesktopState *st) {
    cursor_restore(st);
    DosGfxSurface *s = &st->gfx;

    uint32_t desktop_bg = gfx_rgb(s, 14U, 21U, 32U);
    uint32_t bar_bg = gfx_rgb(s, 11U, 16U, 24U);
    uint32_t bar_fg = gfx_rgb(s, 224U, 234U, 248U);
    uint32_t accent = gfx_rgb(s, 56U, 118U, 192U);

    gfx_fill_rect(s, 0, 0, (int32_t)s->fb.width, (int32_t)s->fb.height, desktop_bg);

    /* Top Status Bar. */
    gfx_fill_rect(s, 0, 0, (int32_t)s->fb.width, TOP_BAR_HEIGHT, bar_bg);
    gfx_draw_line(s, 0, TOP_BAR_HEIGHT, (int32_t)s->fb.width - 1, TOP_BAR_HEIGHT, accent);
    gfx_draw_text(s, 16, 13, "DURGONIX OS V1  |  Desktop Workspace (Tab: Focus | Drag Titlebar)", bar_fg, bar_bg, false, 1);

    DosRtcTime rt;
    user_memzero(&rt, sizeof(rt));
    if (dos_rtc_time(&rt) == SYSCALL_OK) {
        char clk[24];
        char n[8];
        clk[0] = '\0';
        u64_to_dec2(rt.hour, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec2(rt.minute, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec2(rt.second, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), " UTC");
        gfx_draw_text(s, (int32_t)s->fb.width - 114, 13, clk, gfx_rgb(s, 74U, 222U, 128U), bar_bg, false, 1);
    }

    /* Windows Back-To-Front In Z-Order. */
    for (uint32_t z = 0U; z < WM_WINDOW_COUNT; z++) {
        draw_window(st, st->z_order[z]);
    }

    /* Centered 4-Button Desktop Dock (Terminal | SysMon | Files | Reboot). */
    gfx_fill_rect(s, 354, 740, 572, DOCK_BAR_HEIGHT, gfx_rgb(s, 11U, 16U, 24U));
    gfx_draw_rect(s, 354, 740, 572, DOCK_BAR_HEIGHT, accent);
    for (uint32_t idx = 0U; idx < DOCK_ITEM_COUNT; idx++) {
        const DockButton *db = &st->dock[idx];
        bool lit = (idx < WM_WINDOW_COUNT && st->windows[idx].open && st->active_window == idx);
        uint32_t dbg = lit ? gfx_rgb(s, 37U, 99U, 235U) : gfx_rgb(s, 30U, 41U, 59U);
        if (idx == 3U) {
            dbg = gfx_rgb(s, 142U, 40U, 48U);
        }
        gfx_fill_rect(s, db->x, db->y, db->w, db->h, dbg);
        gfx_draw_rect(s, db->x, db->y, db->w, db->h, lit ? gfx_rgb(s, 96U, 175U, 250U) : gfx_rgb(s, 92U, 118U, 152U));
        gfx_draw_text(s, db->x + 18, db->y + 12, db->label, gfx_rgb(s, 248U, 250U, 255U), dbg, false, 1);
    }

    cursor_draw(st);
}

/* -------------------- Offscreen Multi-Stage Boot Animation -------------------- */

static uint32_t anim_pack(const DosGfxSurface *s, uint8_t r, uint8_t g, uint8_t b) {
    return gfx_rgb(s, r, g, b);
}

static uint32_t anim_lerp_rgb(const DosGfxSurface *s,
                              uint8_t r0, uint8_t g0, uint8_t b0,
                              uint8_t r1, uint8_t g1, uint8_t b1,
                              uint32_t num, uint32_t den) {
    if (den == 0U || num >= den) {
        return anim_pack(s, r1, g1, b1);
    }
    uint32_t inv = den - num;
    uint8_t r = (uint8_t)((((uint32_t)r0 * inv) + ((uint32_t)r1 * num)) / den);
    uint8_t g = (uint8_t)((((uint32_t)g0 * inv) + ((uint32_t)g1 * num)) / den);
    uint8_t b = (uint8_t)((((uint32_t)b0 * inv) + ((uint32_t)b1 * num)) / den);
    return anim_pack(s, r, g, b);
}

static void anim_put(int32_t x, int32_t y, uint32_t color) {
    if (x < 0 || y < 0 || x >= ANIM_STAGE_W || y >= ANIM_STAGE_H) {
        return;
    }
    g_anim_buf[(y * ANIM_STAGE_W) + x] = color;
}

static void anim_fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    int32_t x0 = (x < 0) ? 0 : x;
    int32_t y0 = (y < 0) ? 0 : y;
    int32_t x1 = ((x + w) > ANIM_STAGE_W) ? ANIM_STAGE_W : (x + w);
    int32_t y1 = ((y + h) > ANIM_STAGE_H) ? ANIM_STAGE_H : (y + h);
    for (int32_t py = y0; py < y1; py++) {
        uint32_t *row = &g_anim_buf[py * ANIM_STAGE_W];
        for (int32_t px = x0; px < x1; px++) {
            row[px] = color;
        }
    }
}

static void anim_draw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color) {
    int32_t dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = -((y1 >= y0) ? (y1 - y0) : (y0 - y1));
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;
    for (;;) {
        anim_put(x0, y0, color);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int32_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void anim_draw_text(int32_t x, int32_t y, const char *text, uint32_t fg, int32_t scale) {
    int32_t cx = x;
    int32_t step = 8 * scale;
    for (size_t idx = 0U; text[idx] != '\0'; idx++) {
        uint8_t code = (uint8_t)text[idx];
        if (code < 0x20U || code > 0x7EU) {
            code = (uint8_t)' ';
        }
        const uint8_t *glyph = DOS_FONT_8X8[code - 0x20U];
        for (int32_t row = 0; row < 8; row++) {
            uint8_t bits = glyph[row];
            for (int32_t col = 0; col < 8; col++) {
                if ((bits & (0x80U >> (uint32_t)col)) != 0U) {
                    if (scale == 1) {
                        anim_put(cx + col, y + row, fg);
                    } else {
                        anim_fill_rect(cx + (col * scale), y + (row * scale), scale, scale, fg);
                    }
                }
            }
        }
        cx += step;
    }
}

static void anim_blit_center(DosGfxSurface *s) {
    int32_t dst_x = ((int32_t)s->fb.width - ANIM_STAGE_W) / 2;
    int32_t dst_y = ((int32_t)s->fb.height - ANIM_STAGE_H) / 2;
    for (int32_t row = 0; row < ANIM_STAGE_H; row++) {
        volatile uint32_t *dst = &s->pixels[((uint32_t)(dst_y + row) * s->pitch_pixels) + (uint32_t)dst_x];
        const uint32_t *src = &g_anim_buf[row * ANIM_STAGE_W];
        for (int32_t col = 0; col < ANIM_STAGE_W; col++) {
            dst[col] = src[col];
        }
    }
}

static void play_boot_animation(DesktopState *st) {
    /* 64-Step Fixed-Point (Scale 1024) Sine & Cosine Starting At Top (-90 Deg). */
    static const int32_t SIN64[64] = {
        -1024, -1019, -1004, -980, -946, -903, -851, -792,
         -724,  -650,  -569, -483, -392, -297, -199, -100,
            0,   100,   199,  297,  392,  483,  569,  650,
          724,   792,   851,  903,  946,  980, 1004, 1019,
         1024,  1019,  1004,  980,  946,  903,  851,  792,
          724,   650,   569,  483,  392,  297,  199,  100,
            0,  -100,  -199, -297, -392, -483, -569, -650,
         -724,  -792,  -851, -903, -946, -980,-1004,-1019
    };
    static const int32_t COS64[64] = {
            0,   100,   199,  297,  392,  483,  569,  650,
          724,   792,   851,  903,  946,  980, 1004, 1019,
         1024,  1019,  1004,  980,  946,  903,  851,  792,
          724,   650,   569,  483,  392,  297,  199,  100,
            0,  -100,  -199, -297, -392, -483, -569, -650,
         -724,  -792,  -851, -903, -946, -980,-1004,-1019,
        -1024, -1019, -1004, -980, -946, -903, -851, -792,
         -724,  -650,  -569, -483, -392, -297, -199, -100
    };
    static const char *STAGES[4] = {
        "Starting Graphics Compositor...",
        "Mounting Durgonix File System...",
        "Initializing Ring-3 Services...",
        "Launching Desktop Workspace..."
    };

    DosGfxSurface *s = &st->gfx;
    uint32_t bg = anim_pack(s, 8U, 12U, 20U);
    uint32_t track_col = anim_pack(s, 26U, 36U, 54U);
    uint32_t cyan = anim_pack(s, 56U, 189U, 248U);
    uint32_t teal = anim_pack(s, 45U, 212U, 191U);
    uint32_t green = anim_pack(s, 74U, 222U, 128U);
    uint32_t glint = anim_pack(s, 224U, 242U, 254U);

    user_println("[DOS DESKTOP] Playing Boot Splash Animation...");
    gfx_fill_rect(s, 0, 0, (int32_t)s->fb.width, (int32_t)s->fb.height, bg);

    const uint32_t total_frames = 44U;
    const int32_t ecx = ANIM_STAGE_W / 2;
    const int32_t ecy = 68;

    for (uint32_t frame = 0U; frame <= total_frames; frame++) {
        anim_fill_rect(0, 0, ANIM_STAGE_W, ANIM_STAGE_H, bg);

        /* Guide Rings Around Central Emblem. */
        for (uint32_t a = 0U; a < 64U; a++) {
            int32_t gx = ecx + ((42 * COS64[a]) / 1024);
            int32_t gy = ecy + ((42 * SIN64[a]) / 1024);
            anim_put(gx, gy, track_col);
            anim_put(ecx + ((31 * COS64[a]) / 1024), ecy + ((31 * SIN64[a]) / 1024), track_col);
        }

        /* Progressive Glowing Sweep Arc + Orbiting Lead Dot. */
        uint32_t arc_steps = 8U + ((frame * 64U) / total_frames);
        if (arc_steps > 64U) {
            arc_steps = 64U;
        }
        uint32_t base_rot = (frame * 2U) & 63U;
        for (uint32_t step = 0U; step < arc_steps; step++) {
            uint32_t idx = (base_rot + step) & 63U;
            uint32_t col = anim_lerp_rgb(s, 24U, 96U, 168U, 56U, 189U, 248U, step, arc_steps);
            anim_fill_rect(ecx + ((42 * COS64[idx]) / 1024) - 1,
                           ecy + ((42 * SIN64[idx]) / 1024) - 1,
                           3,
                           3,
                           col);
        }
        uint32_t tip_idx = (base_rot + arc_steps) & 63U;
        anim_fill_rect(ecx + ((42 * COS64[tip_idx]) / 1024) - 3,
                       ecy + ((42 * SIN64[tip_idx]) / 1024) - 3,
                       6,
                       6,
                       glint);

        /* Inner Rotating Diamond & Monogram 'D'. */
        uint32_t fade_f = (frame < 16U) ? frame : 16U;
        uint32_t diamond_col = anim_lerp_rgb(s, 8U, 12U, 20U, 74U, 222U, 128U, fade_f, 16U);
        anim_draw_line(ecx, ecy - 24, ecx + 24, ecy, diamond_col);
        anim_draw_line(ecx + 24, ecy, ecx, ecy + 24, diamond_col);
        anim_draw_line(ecx, ecy + 24, ecx - 24, ecy, diamond_col);
        anim_draw_line(ecx - 24, ecy, ecx, ecy - 24, diamond_col);

        uint32_t mono_col = anim_lerp_rgb(s, 8U, 12U, 20U, 248U, 250U, 252U, fade_f, 16U);
        anim_draw_text(ecx - 8, ecy - 8, "D", mono_col, 2);

        /* Title & Version Reveal. */
        uint32_t title_fade = (frame < 18U) ? frame : 18U;
        uint32_t title_col = anim_lerp_rgb(s, 8U, 12U, 20U, 240U, 248U, 255U, title_fade, 18U);
        uint32_t sub_col = anim_lerp_rgb(s, 8U, 12U, 20U, 56U, 189U, 248U, title_fade, 18U);
        anim_draw_text((ANIM_STAGE_W - (11 * 24)) / 2, 130, "DURGONIX OS", title_col, 3);
        anim_draw_text((ANIM_STAGE_W - (28 * 8)) / 2, 166, "VERSION 1.0  |  X86_64 UEFI", sub_col, 1);

        /* Sleek Progress Track With Moving Sheen Highlight. */
        int32_t bar_w = 300;
        int32_t bar_x = (ANIM_STAGE_W - bar_w) / 2;
        int32_t bar_y = 196;
        anim_fill_rect(bar_x, bar_y, bar_w, 8, track_col);
        int32_t fill_w = (int32_t)((frame * (uint32_t)bar_w) / total_frames);
        if (fill_w > 0) {
            int32_t half_w = fill_w / 2;
            anim_fill_rect(bar_x, bar_y + 1, half_w, 6, cyan);
            anim_fill_rect(bar_x + half_w, bar_y + 1, fill_w - half_w, 6, teal);
            int32_t sheen_x = ((int32_t)(frame * 11U) % (bar_w + 40)) - 20;
            if (sheen_x >= 0 && sheen_x < fill_w) {
                int32_t sw = ((sheen_x + 18) <= fill_w) ? 18 : (fill_w - sheen_x);
                anim_fill_rect(bar_x + sheen_x, bar_y + 1, sw, 6, green);
            }
        }

        uint32_t st_idx = (frame * 4U) / (total_frames + 1U);
        if (st_idx > 3U) {
            st_idx = 3U;
        }
        const char *st_msg = STAGES[st_idx];
        anim_draw_text((ANIM_STAGE_W - ((int32_t)user_strlen(st_msg) * 8)) / 2,
                       220,
                       st_msg,
                       anim_pack(s, 148U, 163U, 184U),
                       1);

        anim_blit_center(s);

        DosInputEvent ev;
        (void)dos_input_poll(&ev, 42ULL);
    }
}

static void bring_to_front(DesktopState *st, uint32_t win_idx) {
    uint32_t pos = 0U;
    while (pos < WM_WINDOW_COUNT && st->z_order[pos] != win_idx) {
        pos++;
    }
    while ((pos + 1U) < WM_WINDOW_COUNT) {
        st->z_order[pos] = st->z_order[pos + 1U];
        pos++;
    }
    st->z_order[WM_WINDOW_COUNT - 1U] = win_idx;
    st->active_window = win_idx;
    st->windows[win_idx].open = true;
}

static bool verify_rendered_pixels(const DesktopState *st) {
    uint32_t bg_sample = gfx_get_pixel(&st->gfx, 12, 700);
    uint32_t top_sample = gfx_get_pixel(&st->gfx, 16, 13);
    uint32_t term_sample = gfx_get_pixel(&st->gfx, st->windows[0].x + 20, st->windows[0].y + 44);
    if (bg_sample == top_sample && bg_sample == term_sample) {
        return false;
    }
    return true;
}

int64_t user_main(void) {
    DesktopState *st = &g_desktop;
    user_memzero(st, sizeof(*st));

    if (!gfx_initialize(&st->gfx)) {
        user_println("[DOS DESKTOP] Error: Linear Framebuffer Unavailable");
        return 1;
    }

    (void)user_print("[DOS DESKTOP] Framebuffer Active ");
    user_print_dec(st->gfx.fb.width);
    user_putc('x');
    user_print_dec(st->gfx.fb.height);
    user_putc('@');
    user_print_dec(st->gfx.fb.bpp);
    (void)user_print(" MappedAt=");
    user_print_hex(st->gfx.fb.mapped_address);
    user_putc('\n');

    play_boot_animation(st);

    (void)user_strcpy_bounded(st->term_cwd, "/", sizeof(st->term_cwd));
    (void)user_strcpy_bounded(st->explorer_dir, "/System", sizeof(st->explorer_dir));
    (void)user_strcpy_bounded(st->last_file_status, "Select Directory Or Launch App", sizeof(st->last_file_status));

    st->windows[0] = (WmWindow){.id = 0U, .title = "DOS Terminal", .open = true, .x = 28, .y = 50, .w = 724, .h = 640};
    st->windows[1] = (WmWindow){.id = 1U, .title = "System Monitor", .open = true, .x = 772, .y = 50, .w = 480, .h = 356};
    st->windows[2] = (WmWindow){.id = 2U, .title = "DFS V1 Explorer", .open = true, .x = 772, .y = 422, .w = 480, .h = 268};

    st->z_order[0] = 2U;
    st->z_order[1] = 1U;
    st->z_order[2] = 0U;
    st->active_window = 0U;
    st->dragging_window = -1;

    st->dock[0] = (DockButton){.x = 368, .y = 748, .w = 128, .h = 32, .label = "Terminal"};
    st->dock[1] = (DockButton){.x = 506, .y = 748, .w = 128, .h = 32, .label = "SysMon"};
    st->dock[2] = (DockButton){.x = 644, .y = 748, .w = 128, .h = 32, .label = "Files"};
    st->dock[3] = (DockButton){.x = 782, .y = 748, .w = 128, .h = 32, .label = "Reboot"};

    st->cursor_x = (int32_t)(st->gfx.fb.width / 2ULL);
    st->cursor_y = (int32_t)(st->gfx.fb.height / 2ULL);

    sysmon_sample(st, true);
    term_push_line(st, "Durgonix Operating System V1.0 — Integrated Desktop Terminal");
    term_push_line(st, "Type 'help' For Commands (Try: ls, cat Readme.txt, meminfo, ping 10.0.2.2, run /System/HelloUser.elf).");

    render_desktop_full(st);
    bool px_ok = verify_rendered_pixels(st);
    (void)user_print("[DOS DESKTOP] Rendered Desktop, Dock, Terminal, And Cursor (PixelVerify=");
    (void)user_print(px_ok ? "PASS" : "FAIL");
    user_println(")");
    if (!px_ok) {
        return 2;
    }

    bool internal_shell_exit = false;
    while (!internal_shell_exit) {
        DosInputEvent ev;
        user_memzero(&ev, sizeof(ev));
        int64_t poll_rc = dos_input_poll(&ev, 50ULL);
        if (poll_rc <= 0LL) {
            uint32_t prev_cnt = st->hist_count;
            uint64_t prev_ts = st->last_sample_ms;
            sysmon_sample(st, false);
            if (st->last_sample_ms != prev_ts || st->hist_count != prev_cnt) {
                if (st->windows[1].open) {
                    cursor_restore(st);
                    draw_sysmon_interior(st);
                    cursor_draw(st);
                }
            }
            continue;
        }

        st->routed_events++;

        if (ev.type == DOS_INPUT_MOUSE_MOVE) {
            if (st->dragging_window >= 0 && st->dragging_window < (int32_t)WM_WINDOW_COUNT) {
                WmWindow *dw = &st->windows[st->dragging_window];
                dw->x = ev.x - st->drag_off_x;
                dw->y = ev.y - st->drag_off_y;
                if (dw->y < TOP_BAR_HEIGHT + 4) {
                    dw->y = TOP_BAR_HEIGHT + 4;
                }
                st->cursor_x = ev.x;
                st->cursor_y = ev.y;
                render_desktop_full(st);
            } else {
                cursor_restore(st);
                st->cursor_x = ev.x;
                st->cursor_y = ev.y;
                cursor_draw(st);
            }
            continue;
        }

        if (ev.type == DOS_INPUT_MOUSE_BUTTON) {
            st->cursor_x = ev.x;
            st->cursor_y = ev.y;
            if (ev.pressed == 0U) {
                st->dragging_window = -1;
                continue;
            }

            /* Check Centered 4-Button Dock. */
            bool handled_dock = false;
            for (uint32_t d = 0U; d < DOCK_ITEM_COUNT; d++) {
                const DockButton *db = &st->dock[d];
                if (point_in_rect(ev.x, ev.y, db->x, db->y, db->w, db->h)) {
                    handled_dock = true;
                    if (d < WM_WINDOW_COUNT) {
                        bring_to_front(st, d);
                        render_desktop_full(st);
                    } else if (d == 3U) {
                        dos_reboot();
                    }
                    break;
                }
            }
            if (handled_dock) {
                continue;
            }

            /* Check Windows Top-To-Bottom In Z-Order. */
            for (int32_t z = (int32_t)WM_WINDOW_COUNT - 1; z >= 0; z--) {
                uint32_t widx = st->z_order[z];
                WmWindow *w = &st->windows[widx];
                if (!w->open || !point_in_rect(ev.x, ev.y, w->x, w->y, w->w, w->h)) {
                    continue;
                }

                bring_to_front(st, widx);

                /* Titlebar Close [X] Button. */
                if (point_in_rect(ev.x, ev.y, w->x + w->w - 26, w->y + 2, 24, 24)) {
                    w->open = false;
                    render_desktop_full(st);
                    break;
                }

                /* Titlebar Drag Start. */
                if (point_in_rect(ev.x, ev.y, w->x, w->y, w->w - 26, WM_TITLEBAR_HEIGHT)) {
                    st->dragging_window = (int32_t)widx;
                    st->drag_off_x = ev.x - w->x;
                    st->drag_off_y = ev.y - w->y;
                    render_desktop_full(st);
                    break;
                }

                /* System Monitor [Refresh] Button. */
                if (widx == 1U && point_in_rect(ev.x, ev.y, w->x + w->w - 134, w->y + w->h - 36, 120, 26)) {
                    sysmon_sample(st, true);
                    render_desktop_full(st);
                    break;
                }

                /* DFS Explorer Actions. */
                if (widx == 2U) {
                    int32_t ex_ix = w->x + 12;
                    int32_t ex_iy = w->y + WM_TITLEBAR_HEIGHT + 8;
                    if (point_in_rect(ev.x, ev.y, ex_ix, ex_iy, 54, 22)) {
                        (void)user_strcpy_bounded(st->explorer_dir, "/", sizeof(st->explorer_dir));
                    } else if (point_in_rect(ev.x, ev.y, ex_ix + 62, ex_iy, 88, 22)) {
                        (void)user_strcpy_bounded(st->explorer_dir, "/System", sizeof(st->explorer_dir));
                    } else if (point_in_rect(ev.x, ev.y, w->x + 12, w->y + w->h - 36, 176, 26)) {
                        DosProcessStatus run_st;
                        user_memzero(&run_st, sizeof(run_st));
                        if (dos_exec("/System/HelloUser.elf", &run_st) == SYSCALL_OK) {
                            (void)user_strcpy_bounded(st->last_file_status, "HelloUser.elf Exited Code=42", sizeof(st->last_file_status));
                            if (run_st.output_length > 0U) {
                                term_push_multiline(st, run_st.output);
                            }
                        }
                    } else if (point_in_rect(ev.x, ev.y, w->x + 198, w->y + w->h - 36, 152, 26)) {
                        char rbuf[64];
                        user_memzero(rbuf, sizeof(rbuf));
                        int64_t rgot = dos_fs_read("/Readme.txt", rbuf, sizeof(rbuf) - 1U);
                        if (rgot > 0LL) {
                            rbuf[(size_t)rgot] = '\0';
                            for (size_t ri = 0U; rbuf[ri] != '\0'; ri++) {
                                if (rbuf[ri] == '\n' || rbuf[ri] == '\r') {
                                    rbuf[ri] = '\0';
                                    break;
                                }
                            }
                            (void)user_strcpy_bounded(st->last_file_status, rbuf, sizeof(st->last_file_status));
                        }
                    }
                    render_desktop_full(st);
                    break;
                }

                render_desktop_full(st);
                break;
            }
            continue;
        }

        if (ev.type == DOS_INPUT_KEY && ev.pressed != 0U) {
            char key = (char)ev.ascii;
            if (key == '\t') {
                uint32_t next_win = (st->active_window + 1U) % WM_WINDOW_COUNT;
                bring_to_front(st, next_win);
                render_desktop_full(st);
                continue;
            }

            /* Route Keyboard Input Directly Into Graphical DOS Terminal. */
            if (st->windows[0].open && st->active_window == 0U) {
                if (key == '\n') {
                    term_exec_command(st, &internal_shell_exit);
                    if (!internal_shell_exit) {
                        if (!st->windows[0].open) {
                            render_desktop_full(st);
                        } else {
                            cursor_restore(st);
                            draw_terminal_interior(st);
                            cursor_draw(st);
                        }
                    }
                } else if (key == '\b' || ev.ascii == 0x7FU) {
                    if (st->term_input_len > 0U) {
                        st->term_input[--st->term_input_len] = '\0';
                        cursor_restore(st);
                        draw_terminal_interior(st);
                        cursor_draw(st);
                    }
                } else if (ev.ascii >= 0x20U && ev.ascii <= 0x7EU) {
                    if ((st->term_input_len + 1U) < TERM_INPUT_MAX) {
                        st->term_input[st->term_input_len++] = key;
                        st->term_input[st->term_input_len] = '\0';
                        cursor_restore(st);
                        draw_terminal_interior(st);
                        cursor_draw(st);
                    }
                }
            }
        }
    }

    (void)user_print("[DOS DESKTOP] Terminal Session Complete (Events=");
    user_print_dec(st->routed_events);
    (void)user_print(", Commands=");
    user_print_dec(st->terminal_commands);
    user_println(")");
    user_println("[DOS DESKTOP] Exiting Cleanly");
    return 0;
}
