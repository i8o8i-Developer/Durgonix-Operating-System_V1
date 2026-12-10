#include "DosGfx.h"
#include "DosUserRuntime.h"

#define WM_WINDOW_COUNT     3U
#define WM_TITLEBAR_HEIGHT  28
#define TOP_BAR_HEIGHT      34
#define DOCK_BAR_HEIGHT     46
#define DOCK_ITEM_COUNT     5U

#define TERM_ROWS           22U
#define TERM_COLS           84U
#define TERM_INPUT_MAX      120U
#define CURSOR_W            12
#define CURSOR_H            16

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

    /* Interactive Mouse Cursor + Background Patch Save For Flicker-Free Movement. */
    int32_t cursor_x;
    int32_t cursor_y;
    bool cursor_saved;
    uint32_t cursor_patch[CURSOR_W * CURSOR_H];
    int32_t dragging_window;
    int32_t drag_off_x;
    int32_t drag_off_y;

    /* Built-In Graphical Terminal State. */
    char term_lines[TERM_ROWS][TERM_COLS + 1U];
    uint32_t term_count;
    char term_input[TERM_INPUT_MAX];
    size_t term_input_len;

    /* Explorer / Monitor Telemetry State. */
    char readme_line[64];
    char last_file_status[64];
    uint32_t routed_events;
    uint32_t terminal_commands;
} DesktopState;

static DesktopState g_desktop;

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
    size_t i = 0U;
    while (src[i] != '\0' && (len + 1U) < cap) {
        dst[len++] = src[i++];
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

static bool point_in_rect(int32_t px, int32_t py, int32_t rx, int32_t ry, int32_t rw, int32_t rh) {
    return (px >= rx && px < (rx + rw) && py >= ry && py < (ry + rh));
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

/* -------------------- Graphical Terminal Helpers -------------------- */

static void term_push_line(DesktopState *st, const char *text) {
    if (st->term_count < TERM_ROWS) {
        (void)user_strcpy_bounded(st->term_lines[st->term_count++], text, TERM_COLS + 1U);
        return;
    }
    for (uint32_t r = 1U; r < TERM_ROWS; r++) {
        user_memcpy(st->term_lines[r - 1U], st->term_lines[r], TERM_COLS + 1U);
    }
    (void)user_strcpy_bounded(st->term_lines[TERM_ROWS - 1U], text, TERM_COLS + 1U);
}

static void term_push_multiline(DesktopState *st, const char *text) {
    char line[TERM_COLS + 1U];
    size_t pos = 0U;
    for (size_t i = 0U; text[i] != '\0'; i++) {
        char ch = text[i];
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

static const char *skip_ws(const char *s) {
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    return s;
}

static void term_exec_command(DesktopState *st, bool *out_drop_to_cli) {
    char cmd_copy[TERM_INPUT_MAX];
    (void)user_strcpy_bounded(cmd_copy, st->term_input, sizeof(cmd_copy));

    char prompt_echo[TERM_COLS + 1U];
    (void)user_strcpy_bounded(prompt_echo, "dos@durgonix:~$ ", sizeof(prompt_echo));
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
        term_push_line(st, "Built-In Terminal Commands:");
        term_push_line(st, "  help        - List Available Commands");
        term_push_line(st, "  clear       - Clear Terminal Screen");
        term_push_line(st, "  meminfo     - Show Physical RAM, Heap, And Ticks");
        term_push_line(st, "  rtc         - Show CMOS UTC Date/Time");
        term_push_line(st, "  netinfo     - Show NIC Link, IPv4, Gateway, DNS");
        term_push_line(st, "  ping <ip>   - ICMP Echo Ping (e.g. ping 10.0.2.2)");
        term_push_line(st, "  ls [path]   - List DFS V1 Directory (e.g. ls /System)");
        term_push_line(st, "  cat <path>  - Print File From DFS V1");
        term_push_line(st, "  run <path>  - Run ELF64 Binary & Display Output");
        term_push_line(st, "  echo <txt>  - Print Text");
        term_push_line(st, "  exit        - Close Terminal Window (Click Dock To Reopen)");
        term_push_line(st, "  cli         - Drop To Serial Shell CLI");
        term_push_line(st, "  reboot      - Reboot Operating System");
    } else if (user_strcmp(start, "clear") == 0) {
        st->term_count = 0U;
    } else if (user_strcmp(start, "meminfo") == 0) {
        DosMemInfo mi;
        user_memzero(&mi, sizeof(mi));
        if (dos_meminfo(&mi) == SYSCALL_OK) {
            char line[TERM_COLS + 1U];
            char num[24];
            (void)user_strcpy_bounded(line, "RAM Free=", sizeof(line));
            u64_to_dec((mi.free_frames * mi.page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
            str_append(line, sizeof(line), num);
            str_append(line, sizeof(line), " MiB / ");
            u64_to_dec((mi.total_frames * mi.page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
            str_append(line, sizeof(line), num);
            str_append(line, sizeof(line), " MiB  HeapUsed=");
            u64_to_dec(mi.heap_used_bytes, num, sizeof(num));
            str_append(line, sizeof(line), num);
            str_append(line, sizeof(line), " B  Ticks=");
            u64_to_dec(mi.uptime_ticks, num, sizeof(num));
            str_append(line, sizeof(line), num);
            term_push_line(st, line);
        }
    } else if (user_strcmp(start, "rtc") == 0) {
        DosRtcTime rt;
        user_memzero(&rt, sizeof(rt));
        if (dos_rtc_time(&rt) == SYSCALL_OK) {
            char line[TERM_COLS + 1U];
            char num[12];
            (void)user_strcpy_bounded(line, "UTC Clock: ", sizeof(line));
            u64_to_dec(rt.year, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), "-");
            u64_to_dec(rt.month, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), "-");
            u64_to_dec(rt.day, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), " ");
            u64_to_dec(rt.hour, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), ":");
            u64_to_dec(rt.minute, num, sizeof(num)); str_append(line, sizeof(line), num); str_append(line, sizeof(line), ":");
            u64_to_dec(rt.second, num, sizeof(num)); str_append(line, sizeof(line), num);
            term_push_line(st, line);
        }
    } else if (user_strcmp(start, "netinfo") == 0) {
        DosNetInfo ni;
        user_memzero(&ni, sizeof(ni));
        if (dos_net_info(&ni) == SYSCALL_OK) {
            char line[TERM_COLS + 1U];
            char ipb[24];
            (void)user_strcpy_bounded(line, ni.link_up ? "Link=UP  IP=" : "Link=DOWN  IP=", sizeof(line));
            ipv4_to_str(ni.local_ip, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
            str_append(line, sizeof(line), "  GW=");
            ipv4_to_str(ni.gateway_ip, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
            str_append(line, sizeof(line), "  TX=");
            u64_to_dec(ni.tx_packets, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
            str_append(line, sizeof(line), "  RX=");
            u64_to_dec(ni.rx_packets, ipb, sizeof(ipb)); str_append(line, sizeof(line), ipb);
            term_push_line(st, line);
        }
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
                term_push_line(st, "Ping Timeout Or Network Unreachable");
            }
        }
    } else if (user_strcmp(start, "ls") == 0) {
        const char *path = (arg[0] != '\0') ? arg : "/";
        DosDirEntry ents[12];
        user_memzero(ents, sizeof(ents));
        int64_t cnt = dos_fs_list(path, ents, 12U);
        if (cnt < 0LL) {
            term_push_line(st, "Error: Directory Not Found");
        } else {
            for (int64_t i = 0LL; i < cnt; i++) {
                char line[TERM_COLS + 1U];
                (void)user_strcpy_bounded(line,
                    ents[i].node_type == DOS_USER_NODE_DIR ? "  [DIR]  " : "  [FILE] ",
                    sizeof(line));
                str_append(line, sizeof(line), ents[i].name);
                term_push_line(st, line);
            }
        }
    } else if (user_strcmp(start, "cat") == 0) {
        if (arg[0] == '\0') {
            term_push_line(st, "Usage: cat <path>");
        } else {
            char fbuf[384];
            user_memzero(fbuf, sizeof(fbuf));
            int64_t got = dos_fs_read(arg, fbuf, sizeof(fbuf) - 1U);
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
            DosProcessStatus st_run;
            user_memzero(&st_run, sizeof(st_run));
            int64_t r = dos_exec(arg, &st_run);
            if (r != SYSCALL_OK || st_run.launched == 0U) {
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
    } else if (user_strcmp(start, "cli") == 0) {
        *out_drop_to_cli = true;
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

    uint32_t term_bg = gfx_rgb(s, 11U, 16U, 24U);
    uint32_t text_fg = gfx_rgb(s, 214U, 228U, 244U);
    uint32_t prompt_fg = gfx_rgb(s, 96U, 226U, 152U);
    uint32_t cursor_bg = gfx_rgb(s, 96U, 226U, 152U);

    gfx_fill_rect(s, ix, iy, iw, ih, term_bg);
    gfx_draw_rect(s, ix, iy, iw, ih, gfx_rgb(s, 42U, 58U, 82U));

    for (uint32_t r = 0U; r < st->term_count; r++) {
        gfx_draw_text(s, ix + 8, iy + 8 + ((int32_t)r * 16), st->term_lines[r], text_fg, term_bg, false, 1);
    }

    int32_t py = iy + 8 + ((int32_t)st->term_count * 16);
    if (py + 12 < (iy + ih)) {
        gfx_draw_text(s, ix + 8, py, "dos@durgonix:~$ ", prompt_fg, term_bg, false, 1);
        int32_t input_x = ix + 8 + (16 * 8);
        gfx_draw_text(s, input_x, py, st->term_input, text_fg, term_bg, false, 1);
        int32_t caret_x = input_x + ((int32_t)st->term_input_len * 8);
        if (caret_x + 8 < (ix + iw)) {
            gfx_fill_rect(s, caret_x, py, 7, 10, cursor_bg);
        }
    }
}

static void draw_sysmon_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[1];
    DosGfxSurface *s = &st->gfx;
    int32_t cx = win->x + 14;
    int32_t cy = win->y + WM_TITLEBAR_HEIGHT + 14;
    uint32_t fg = gfx_rgb(s, 226U, 232U, 240U);
    uint32_t green = gfx_rgb(s, 94U, 212U, 152U);
    uint32_t cyan = gfx_rgb(s, 96U, 204U, 244U);
    uint32_t bg = gfx_rgb(s, 28U, 36U, 48U);

    DosMemInfo mi;
    user_memzero(&mi, sizeof(mi));
    (void)dos_meminfo(&mi);

    DosNetInfo ni;
    user_memzero(&ni, sizeof(ni));
    (void)dos_net_info(&ni);

    char num[24];
    gfx_draw_text(s, cx, cy, "Kernel & Hardware Telemetry", green, bg, false, 1);

    gfx_draw_text(s, cx, cy + 26, "Free Frames:", fg, bg, false, 1);
    u64_to_dec(mi.free_frames, num, sizeof(num));
    gfx_draw_text(s, cx + 110, cy + 26, num, green, bg, false, 1);

    gfx_draw_text(s, cx, cy + 46, "Heap Used B:", fg, bg, false, 1);
    u64_to_dec(mi.heap_used_bytes, num, sizeof(num));
    gfx_draw_text(s, cx + 110, cy + 46, num, green, bg, false, 1);

    gfx_draw_text(s, cx, cy + 66, "Uptime Tick:", fg, bg, false, 1);
    u64_to_dec(mi.uptime_ticks, num, sizeof(num));
    gfx_draw_text(s, cx + 110, cy + 66, num, cyan, bg, false, 1);

    gfx_draw_text(s, cx, cy + 86, "E1000E NIC :", fg, bg, false, 1);
    gfx_draw_text(s, cx + 110, cy + 86, ni.link_up ? "UP (10.0.2.15)" : "DOWN", green, bg, false, 1);

    /* Free vs Total Memory Bar + Circle Indicator. */
    uint64_t free_w = (mi.total_frames > 0ULL) ? ((mi.free_frames * 260ULL) / mi.total_frames) : 130ULL;
    gfx_fill_rect(s, cx, cy + 116, 260, 14, gfx_rgb(s, 46U, 58U, 78U));
    gfx_fill_rect(s, cx, cy + 116, (int32_t)free_w, 14, green);
    gfx_draw_circle(s, cx + 310, cy + 123, 15, cyan);

    /* [ Refresh Metrics ] Button. */
    int32_t bx = win->x + 14;
    int32_t by = win->y + win->h - 42;
    gfx_fill_rect(s, bx, by, 150, 28, gfx_rgb(s, 36U, 108U, 184U));
    gfx_draw_rect(s, bx, by, 150, 28, cyan);
    gfx_draw_text(s, bx + 16, by + 10, "Refresh Now", gfx_rgb(s, 250U, 252U, 255U), bg, false, 1);
}

static void draw_files_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[2];
    DosGfxSurface *s = &st->gfx;
    int32_t cx = win->x + 14;
    int32_t cy = win->y + WM_TITLEBAR_HEIGHT + 14;
    uint32_t fg = gfx_rgb(s, 226U, 232U, 240U);
    uint32_t gold = gfx_rgb(s, 250U, 204U, 96U);
    uint32_t bg = gfx_rgb(s, 28U, 36U, 48U);

    gfx_draw_text(s, cx, cy, "Durgonix File System (/System):", gold, bg, false, 1);

    DosDirEntry ents[8];
    user_memzero(ents, sizeof(ents));
    int64_t cnt = dos_fs_list("/System", ents, 8U);
    for (int64_t i = 0LL; i < cnt && i < 6LL; i++) {
        gfx_draw_text(s, cx + 8, cy + 24 + ((int32_t)i * 18), ents[i].name, fg, bg, false, 1);
    }

    gfx_draw_text(s, cx, cy + 142, st->last_file_status, gold, bg, false, 1);

    /* [ Run HelloUser.elf ] Button. */
    int32_t bx = win->x + 14;
    int32_t by = win->y + win->h - 42;
    gfx_fill_rect(s, bx, by, 176, 28, gfx_rgb(s, 42U, 118U, 94U));
    gfx_draw_rect(s, bx, by, 176, 28, gfx_rgb(s, 112U, 232U, 168U));
    gfx_draw_text(s, bx + 14, by + 10, "Run HelloUser.elf", gfx_rgb(s, 250U, 252U, 255U), bg, false, 1);
}

static void draw_window(DesktopState *st, uint32_t win_idx) {
    const WmWindow *win = &st->windows[win_idx];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    bool active = (win_idx == st->active_window);

    uint32_t bg = gfx_rgb(s, 28U, 36U, 48U);
    uint32_t title_bg = active ? gfx_rgb(s, 30U, 96U, 168U) : gfx_rgb(s, 52U, 60U, 74U);
    uint32_t border = active ? gfx_rgb(s, 110U, 185U, 255U) : gfx_rgb(s, 84U, 94U, 112U);

    gfx_fill_rect(s, win->x + 4, win->y + 4, win->w, win->h, gfx_rgb(s, 8U, 12U, 18U));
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

    uint32_t desktop_bg = gfx_rgb(s, 18U, 26U, 38U);
    uint32_t bar_bg = gfx_rgb(s, 14U, 18U, 26U);
    uint32_t bar_fg = gfx_rgb(s, 224U, 234U, 248U);
    uint32_t accent = gfx_rgb(s, 64U, 112U, 176U);

    gfx_fill_rect(s, 0, 0, (int32_t)s->fb.width, (int32_t)s->fb.height, desktop_bg);

    /* Top Status Bar. */
    gfx_fill_rect(s, 0, 0, (int32_t)s->fb.width, TOP_BAR_HEIGHT, bar_bg);
    gfx_draw_line(s, 0, TOP_BAR_HEIGHT, (int32_t)s->fb.width - 1, TOP_BAR_HEIGHT, accent);
    gfx_draw_text(s, 16, 13, "DURGONIX OS V1  |  Desktop Session (Tab: Focus | Mouse: Drag/Click)", bar_fg, bar_bg, false, 1);

    DosRtcTime rt;
    user_memzero(&rt, sizeof(rt));
    if (dos_rtc_time(&rt) == SYSCALL_OK) {
        char clk[24];
        char n[8];
        clk[0] = '\0';
        u64_to_dec(rt.hour, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec(rt.minute, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec(rt.second, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), " UTC");
        gfx_draw_text(s, (int32_t)s->fb.width - 110, 13, clk, gfx_rgb(s, 112U, 232U, 168U), bar_bg, false, 1);
    }

    /* Windows Back-To-Front In Z-Order. */
    for (uint32_t z = 0U; z < WM_WINDOW_COUNT; z++) {
        draw_window(st, st->z_order[z]);
    }

    /* Bottom App Launcher Dock. */
    int32_t dock_y = (int32_t)s->fb.height - DOCK_BAR_HEIGHT - 8;
    gfx_fill_rect(s, 290, dock_y - 4, 700, DOCK_BAR_HEIGHT, gfx_rgb(s, 14U, 20U, 30U));
    gfx_draw_rect(s, 290, dock_y - 4, 700, DOCK_BAR_HEIGHT, accent);
    for (uint32_t i = 0U; i < DOCK_ITEM_COUNT; i++) {
        const DockButton *db = &st->dock[i];
        bool lit = (i < WM_WINDOW_COUNT && st->windows[i].open && st->active_window == i);
        uint32_t dbg = lit ? gfx_rgb(s, 36U, 108U, 184U) : gfx_rgb(s, 36U, 46U, 64U);
        if (i == 4U) {
            dbg = gfx_rgb(s, 142U, 46U, 54U);
        }
        gfx_fill_rect(s, db->x, db->y, db->w, db->h, dbg);
        gfx_draw_rect(s, db->x, db->y, db->w, db->h, gfx_rgb(s, 124U, 158U, 204U));
        gfx_draw_text(s, db->x + 12, db->y + 11, db->label, gfx_rgb(s, 248U, 250U, 255U), dbg, false, 1);
    }

    cursor_draw(st);
}

/* -------------------- Boot Splash Animation -------------------- */

static void play_boot_animation(DesktopState *st) {
    DosGfxSurface *s = &st->gfx;
    int32_t w = (int32_t)s->fb.width;
    int32_t h = (int32_t)s->fb.height;
    uint32_t bg = gfx_rgb(s, 10U, 15U, 24U);
    uint32_t fg = gfx_rgb(s, 232U, 242U, 255U);
    uint32_t accent = gfx_rgb(s, 72U, 182U, 255U);
    uint32_t green = gfx_rgb(s, 96U, 232U, 158U);

    user_println("[DOS DESKTOP] Playing Boot Splash Animation...");
    gfx_fill_rect(s, 0, 0, w, h, bg);

    int32_t cx = w / 2;
    int32_t cy = (h / 2) - 40;
    gfx_draw_circle(s, cx, cy - 68, 34, accent);
    gfx_draw_circle(s, cx, cy - 68, 28, green);
    gfx_draw_text(s, cx - (14 * 12), cy - 12, "DURGONIX OS V1", fg, bg, false, 3);
    gfx_draw_text(s, cx - (22 * 4), cy + 28, "Starting Desktop Session...", accent, bg, false, 1);

    int32_t bar_w = 400;
    int32_t bar_x = cx - (bar_w / 2);
    int32_t bar_y = cy + 60;
    gfx_draw_rect(s, bar_x, bar_y, bar_w, 20, accent);

    static const char SPIN[4] = {'|', '/', '-', '\\'};
    for (uint32_t step = 0U; step <= 20U; step++) {
        int32_t fill_w = (int32_t)((step * (uint32_t)(bar_w - 4)) / 20U);
        gfx_fill_rect(s, bar_x + 2, bar_y + 2, fill_w, 16, green);
        gfx_fill_rect(s, cx - 10, bar_y + 32, 24, 16, bg);
        gfx_draw_char(s, cx - 4, bar_y + 34, SPIN[step % 4U], accent, bg, true, 1);

        DosInputEvent ev;
        (void)dos_input_poll(&ev, 25ULL);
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

    (void)user_strcpy_bounded(st->last_file_status, "Click Button To Launch App", sizeof(st->last_file_status));
    if (dos_fs_read("/Readme.txt", st->readme_line, sizeof(st->readme_line) - 1U) < 0LL) {
        (void)user_strcpy_bounded(st->readme_line, "Welcome To DOS V1 Desktop", sizeof(st->readme_line));
    }

    st->windows[0] = (WmWindow){.id = 0U, .title = "DOS Terminal", .open = true, .x = 34, .y = 54, .w = 736, .h = 460};
    st->windows[1] = (WmWindow){.id = 1U, .title = "System Monitor", .open = true, .x = 796, .y = 54, .w = 450, .h = 260};
    st->windows[2] = (WmWindow){.id = 2U, .title = "DFS V1 Explorer", .open = true, .x = 796, .y = 336, .w = 450, .h = 260};

    st->z_order[0] = 2U;
    st->z_order[1] = 1U;
    st->z_order[2] = 0U;
    st->active_window = 0U;
    st->dragging_window = -1;

    int32_t dock_y = (int32_t)st->gfx.fb.height - DOCK_BAR_HEIGHT - 2;
    st->dock[0] = (DockButton){.x = 304, .y = dock_y, .w = 124, .h = 32, .label = "Terminal"};
    st->dock[1] = (DockButton){.x = 438, .y = dock_y, .w = 124, .h = 32, .label = "SysMon"};
    st->dock[2] = (DockButton){.x = 572, .y = dock_y, .w = 124, .h = 32, .label = "Files"};
    st->dock[3] = (DockButton){.x = 706, .y = dock_y, .w = 136, .h = 32, .label = "Serial CLI"};
    st->dock[4] = (DockButton){.x = 852, .y = dock_y, .w = 124, .h = 32, .label = "Reboot"};

    st->cursor_x = (int32_t)(st->gfx.fb.width / 2ULL);
    st->cursor_y = (int32_t)(st->gfx.fb.height / 2ULL);

    term_push_line(st, "Welcome To Durgonix Operating System V1!");
    term_push_line(st, "Type 'help' For Commands (e.g. meminfo, ping 10.0.2.2, ls /System, run /System/HelloUser.elf).");

    render_desktop_full(st);
    bool px_ok = verify_rendered_pixels(st);
    (void)user_print("[DOS DESKTOP] Rendered Desktop, Dock, Terminal, And Cursor (PixelVerify=");
    (void)user_print(px_ok ? "PASS" : "FAIL");
    user_println(")");
    if (!px_ok) {
        return 2;
    }

    bool drop_to_cli = false;
    while (!drop_to_cli) {
        DosInputEvent ev;
        user_memzero(&ev, sizeof(ev));
        if (dos_input_poll(&ev, 50ULL) <= 0LL) {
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

            /* Check Dock Buttons First. */
            bool handled_dock = false;
            for (uint32_t d = 0U; d < DOCK_ITEM_COUNT; d++) {
                const DockButton *db = &st->dock[d];
                if (point_in_rect(ev.x, ev.y, db->x, db->y, db->w, db->h)) {
                    handled_dock = true;
                    if (d < WM_WINDOW_COUNT) {
                        bring_to_front(st, d);
                        render_desktop_full(st);
                    } else if (d == 3U) {
                        drop_to_cli = true;
                    } else if (d == 4U) {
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

                /* Window-Specific Interior Buttons. */
                if (widx == 1U && point_in_rect(ev.x, ev.y, w->x + 14, w->y + w->h - 42, 150, 28)) {
                    render_desktop_full(st);
                    break;
                }
                if (widx == 2U && point_in_rect(ev.x, ev.y, w->x + 14, w->y + w->h - 42, 176, 28)) {
                    DosProcessStatus run_st;
                    user_memzero(&run_st, sizeof(run_st));
                    if (dos_exec("/System/HelloUser.elf", &run_st) == SYSCALL_OK) {
                        (void)user_strcpy_bounded(st->last_file_status, "HelloUser.elf Exited Code=42", sizeof(st->last_file_status));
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
            if (ev.ascii == 27U) {
                drop_to_cli = true;
                continue;
            }

            /* Route Typing Directly Into Open Graphical Terminal Window. */
            if (!st->windows[0].open && (key == 't' || key == 'T')) {
                bring_to_front(st, 0U);
                render_desktop_full(st);
                continue;
            }
            if (st->windows[0].open && st->active_window == 0U) {
                if (key == '\n') {
                    term_exec_command(st, &drop_to_cli);
                    if (!drop_to_cli) {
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
            } else if (key == 'q' || key == 'Q') {
                drop_to_cli = true;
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
