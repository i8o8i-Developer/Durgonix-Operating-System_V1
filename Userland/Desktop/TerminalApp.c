#include "DesktopInternal.h"

void term_push_line(DesktopState *st, const char *text) {
    if (st->term_count < TERM_ROWS) {
        (void)user_strcpy_bounded(st->term_lines[st->term_count++], text, TERM_COLS + 1U);
        return;
    }
    for (uint32_t row = 1U; row < TERM_ROWS; row++) {
        user_memcpy(st->term_lines[row - 1U], st->term_lines[row], TERM_COLS + 1U);
    }
    (void)user_strcpy_bounded(st->term_lines[TERM_ROWS - 1U], text, TERM_COLS + 1U);
}

void term_push_multiline(DesktopState *st, const char *text) {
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
    desktop_str_append(out, cap, st->term_cwd);
    desktop_str_append(out, cap, "$ ");
}

void term_exec_command(DesktopState *st, bool *out_logout, bool *out_internal_shell_exit) {
    char cmd_copy[TERM_INPUT_MAX];
    (void)user_strcpy_bounded(cmd_copy, st->term_input, sizeof(cmd_copy));

    char prompt_echo[TERM_COLS + 1U];
    build_prompt_string(st, prompt_echo, sizeof(prompt_echo));
    desktop_str_append(prompt_echo, sizeof(prompt_echo), cmd_copy);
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
        term_push_line(st, "DOS Terminal Commands:");
        term_push_line(st, "  help        - List Commands");
        term_push_line(st, "  clear       - Clear Terminal Screen");
        term_push_line(st, "  pwd / cd    - Show Or Change Directory (cd System)");
        term_push_line(st, "  ls [path]   - List DFS V1 Directory");
        term_push_line(st, "  cat <file>  - Print File (e.g. cat Readme.txt)");
        term_push_line(st, "  run <elf>   - Run ELF64 Binary & Print Stdout");
        term_push_line(st, "  meminfo     - Show RAM, Heap, And Uptime");
        term_push_line(st, "  rtc         - Show CMOS UTC Date And Time");
        term_push_line(st, "  netinfo     - Show E1000E NIC, IPv4, Gateway");
        term_push_line(st, "  ping <ip>   - ICMP Echo Ping (ping 10.0.2.2)");
        term_push_line(st, "  echo / pid  - Print Text Or Session PID");
        term_push_line(st, "  ver         - OS Architecture & Version");
        term_push_line(st, "  exit        - Close Terminal Window");
        term_push_line(st, "  logout      - Sign Out To Login Screen");
        term_push_line(st, "  reboot      - Reboot Operating System");
        term_push_line(st, "  poweroff    - Shut Down Operating System");
    } else if (user_strcmp(start, "clear") == 0) {
        st->term_count = 0U;
    } else if (user_strcmp(start, "pwd") == 0) {
        term_push_line(st, st->term_cwd);
    } else if (user_strcmp(start, "cd") == 0) {
        char target[TERM_CWD_MAX];
        desktop_resolve_vfs_path(st->term_cwd, (arg[0] != '\0') ? arg : "/", target, sizeof(target));
        DosDirEntry ents[2];
        user_memzero(ents, sizeof(ents));
        if (dos_fs_list(target, ents, 2U) >= 0LL) {
            (void)user_strcpy_bounded(st->term_cwd, target, sizeof(st->term_cwd));
        } else {
            term_push_line(st, "Error: Directory Not Found");
        }
    } else if (user_strcmp(start, "ver") == 0 || user_strcmp(start, "uname") == 0) {
        term_push_line(st, "Durgonix OS V1.0 (x86_64 UEFI, DFS V1, ABI 1)");
    } else if (user_strcmp(start, "meminfo") == 0) {
        sysmon_sample(st, true);
        const DosMemInfo *mi = &st->last_mem;
        char line[TERM_COLS + 1U];
        char num[24];
        (void)user_strcpy_bounded(line, "RAM Free=", sizeof(line));
        desktop_u64_to_dec((mi->free_frames * mi->page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
        desktop_str_append(line, sizeof(line), num);
        desktop_str_append(line, sizeof(line), " MiB / ");
        desktop_u64_to_dec((mi->total_frames * mi->page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
        desktop_str_append(line, sizeof(line), num);
        desktop_str_append(line, sizeof(line), " MiB  Heap=");
        desktop_u64_to_dec(mi->heap_used_bytes / 1024ULL, num, sizeof(num));
        desktop_str_append(line, sizeof(line), num);
        desktop_str_append(line, sizeof(line), " KiB");
        term_push_line(st, line);
    } else if (user_strcmp(start, "rtc") == 0) {
        DosRtcTime rt;
        user_memzero(&rt, sizeof(rt));
        if (dos_rtc_time(&rt) == SYSCALL_OK) {
            char line[TERM_COLS + 1U];
            char num[12];
            (void)user_strcpy_bounded(line, "UTC Clock: ", sizeof(line));
            desktop_u64_to_dec(rt.year, num, sizeof(num)); desktop_str_append(line, sizeof(line), num); desktop_str_append(line, sizeof(line), "-");
            desktop_u64_to_dec2(rt.month, num, sizeof(num)); desktop_str_append(line, sizeof(line), num); desktop_str_append(line, sizeof(line), "-");
            desktop_u64_to_dec2(rt.day, num, sizeof(num)); desktop_str_append(line, sizeof(line), num); desktop_str_append(line, sizeof(line), " ");
            desktop_u64_to_dec2(rt.hour, num, sizeof(num)); desktop_str_append(line, sizeof(line), num); desktop_str_append(line, sizeof(line), ":");
            desktop_u64_to_dec2(rt.minute, num, sizeof(num)); desktop_str_append(line, sizeof(line), num); desktop_str_append(line, sizeof(line), ":");
            desktop_u64_to_dec2(rt.second, num, sizeof(num)); desktop_str_append(line, sizeof(line), num);
            term_push_line(st, line);
        }
    } else if (user_strcmp(start, "netinfo") == 0) {
        sysmon_sample(st, true);
        const DosNetInfo *ni = &st->last_net;
        char line[TERM_COLS + 1U];
        char ipb[24];
        (void)user_strcpy_bounded(line, ni->link_up ? "Link=UP  IP=" : "Link=DOWN  IP=", sizeof(line));
        desktop_ipv4_to_str(ni->local_ip, ipb, sizeof(ipb)); desktop_str_append(line, sizeof(line), ipb);
        desktop_str_append(line, sizeof(line), "  GW=");
        desktop_ipv4_to_str(ni->gateway_ip, ipb, sizeof(ipb)); desktop_str_append(line, sizeof(line), ipb);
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
                desktop_ipv4_to_str(tip, buf, sizeof(buf)); desktop_str_append(line, sizeof(line), buf);
                desktop_str_append(line, sizeof(line), " RTT=");
                desktop_u64_to_dec(rtt, buf, sizeof(buf)); desktop_str_append(line, sizeof(line), buf);
                desktop_str_append(line, sizeof(line), " ms");
                term_push_line(st, line);
            } else {
                term_push_line(st, "Error: Ping Timeout Or Unreachable");
            }
        }
    } else if (user_strcmp(start, "ls") == 0) {
        char target[TERM_CWD_MAX];
        desktop_resolve_vfs_path(st->term_cwd, arg, target, sizeof(target));
        DosDirEntry ents[EXP_MAX_ENTRIES];
        user_memzero(ents, sizeof(ents));
        int64_t cnt = dos_fs_list(target, ents, EXP_MAX_ENTRIES);
        if (cnt < 0LL) {
            term_push_line(st, "Error: Directory Not Found");
        } else {
            for (int64_t idx = 0LL; idx < cnt; idx++) {
                char line[TERM_COLS + 1U];
                (void)user_strcpy_bounded(line,
                    ents[idx].node_type == DOS_USER_NODE_DIR ? "  [DIR]  " : "  [FILE] ",
                    sizeof(line));
                desktop_str_append(line, sizeof(line), ents[idx].name);
                term_push_line(st, line);
            }
        }
    } else if (user_strcmp(start, "cat") == 0) {
        if (arg[0] == '\0') {
            term_push_line(st, "Usage: cat <path>");
        } else {
            char target[TERM_CWD_MAX];
            desktop_resolve_vfs_path(st->term_cwd, arg, target, sizeof(target));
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
            desktop_resolve_vfs_path(st->term_cwd, arg, target, sizeof(target));
            if (user_strcmp(target, "/System/Shell.elf") == 0) {
                term_push_line(st, "Already Inside Built-In Terminal (Use 'tty-shell' For Serial)");
            } else if (user_strcmp(target, "/System/Desktop.elf") == 0) {
                term_push_line(st, "Desktop Session Is Already Active");
            } else {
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
                        (void)user_strcpy_bounded(line, "[FAULT ISOLATED] Vector=", sizeof(line));
                        desktop_u64_to_dec(st_run.fault_vector, num, sizeof(num));
                        desktop_str_append(line, sizeof(line), num);
                        desktop_str_append(line, sizeof(line), " (OS Safe)");
                    } else {
                        (void)user_strcpy_bounded(line, "[PROCESS] PID=", sizeof(line));
                        desktop_u64_to_dec(st_run.process_id, num, sizeof(num));
                        desktop_str_append(line, sizeof(line), num);
                        desktop_str_append(line, sizeof(line), " Code=");
                        desktop_i64_to_dec(st_run.exit_code, num, sizeof(num));
                        desktop_str_append(line, sizeof(line), num);
                    }
                    term_push_line(st, line);
                }
            }
        }
    } else if (user_strcmp(start, "echo") == 0) {
        term_push_line(st, arg);
    } else if (user_strcmp(start, "pid") == 0) {
        char line[TERM_COLS + 1U];
        char num[24];
        (void)user_strcpy_bounded(line, "Desktop Session PID=", sizeof(line));
        desktop_u64_to_dec((uint64_t)dos_getpid(), num, sizeof(num));
        desktop_str_append(line, sizeof(line), num);
        term_push_line(st, line);
    } else if (user_strcmp(start, "exit") == 0) {
        st->windows[0].open = false;
    } else if (user_strcmp(start, "logout") == 0) {
        *out_logout = true;
    } else if (user_strcmp(start, "tty-shell") == 0) {
        *out_internal_shell_exit = true;
    } else if (user_strcmp(start, "reboot") == 0) {
        dos_reboot();
    } else if (user_strcmp(start, "poweroff") == 0 || user_strcmp(start, "shutdown") == 0) {
        dos_poweroff();
    } else {
        char line[TERM_COLS + 1U];
        (void)user_strcpy_bounded(line, "Unknown Command: ", sizeof(line));
        desktop_str_append(line, sizeof(line), start);
        desktop_str_append(line, sizeof(line), " (Type 'help')");
        term_push_line(st, line);
    }
}

void draw_terminal_interior(DesktopState *st) {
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

    uint32_t max_vis_cols = (iw > 24) ? (uint32_t)((iw - 16) / 8) : 10U;
    uint32_t max_vis_rows = (ih > 36) ? (uint32_t)((ih - 28) / 16) : 4U;
    uint32_t start_row = (st->term_count > max_vis_rows) ? (st->term_count - max_vis_rows) : 0U;

    for (uint32_t row = start_row; row < st->term_count; row++) {
        const char *txt = st->term_lines[row];
        char vis[TERM_COLS + 1U];
        (void)user_strcpy_bounded(vis, txt, (max_vis_cols + 1U < sizeof(vis)) ? (max_vis_cols + 1U) : sizeof(vis));
        uint32_t fg = text_fg;
        if (user_strncmp(txt, "Error:", 6U) == 0 || user_strncmp(txt, "[FAULT", 6U) == 0) {
            fg = err_fg;
        } else if (user_strncmp(txt, "dos@durgonix:", 13U) == 0 || user_strncmp(txt, "[PROCESS]", 9U) == 0) {
            fg = ok_fg;
        }
        gfx_draw_text(s, ix + 8, iy + 8 + ((int32_t)(row - start_row) * 16), vis, fg, term_bg, false, 1);
    }

    char prompt_str[48];
    build_prompt_string(st, prompt_str, sizeof(prompt_str));
    int32_t py = iy + 8 + ((int32_t)(st->term_count - start_row) * 16);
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
