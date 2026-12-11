#include "DesktopInternal.h"

void desktop_u64_to_dec(uint64_t val, char *buf, size_t cap) {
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

void desktop_u64_to_dec2(uint64_t val, char *buf, size_t cap) {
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
    desktop_u64_to_dec(val, buf, cap);
}

void desktop_u8_to_hex2(uint8_t val, char *buf, size_t cap) {
    static const char HEX[] = "0123456789ABCDEF";
    if (cap < 3U) {
        return;
    }
    buf[0] = HEX[(val >> 4U) & 0x0FU];
    buf[1] = HEX[val & 0x0FU];
    buf[2] = '\0';
}

void desktop_i64_to_dec(int64_t val, char *buf, size_t cap) {
    if (cap == 0U) {
        return;
    }
    if (val < 0LL) {
        buf[0] = '-';
        desktop_u64_to_dec((uint64_t)(-(val + 1LL)) + 1ULL, buf + 1, cap - 1U);
    } else {
        desktop_u64_to_dec((uint64_t)val, buf, cap);
    }
}

void desktop_str_append(char *dst, size_t cap, const char *src) {
    size_t len = user_strlen(dst);
    size_t pos = 0U;
    while (src[pos] != '\0' && (len + 1U) < cap) {
        dst[len++] = src[pos++];
    }
    dst[len] = '\0';
}

bool desktop_str_ends_with(const char *str, const char *suffix) {
    size_t sl = user_strlen(str);
    size_t sufl = user_strlen(suffix);
    if (sl < sufl) {
        return false;
    }
    return user_strcmp(str + (sl - sufl), suffix) == 0;
}

void desktop_format_size_short(uint32_t bytes, char *buf, size_t cap) {
    char num[16];
    buf[0] = '\0';
    if (bytes < 1024U) {
        desktop_u64_to_dec((uint64_t)bytes, num, sizeof(num));
        desktop_str_append(buf, cap, num);
        desktop_str_append(buf, cap, " B");
    } else {
        desktop_u64_to_dec((uint64_t)((bytes + 512U) / 1024U), num, sizeof(num));
        desktop_str_append(buf, cap, num);
        desktop_str_append(buf, cap, " KB");
    }
}

void desktop_ipv4_to_str(uint32_t ip, char *buf, size_t cap) {
    buf[0] = '\0';
    char part[8];
    desktop_u64_to_dec((ip >> 24U) & 0xFFU, part, sizeof(part));
    desktop_str_append(buf, cap, part);
    desktop_str_append(buf, cap, ".");
    desktop_u64_to_dec((ip >> 16U) & 0xFFU, part, sizeof(part));
    desktop_str_append(buf, cap, part);
    desktop_str_append(buf, cap, ".");
    desktop_u64_to_dec((ip >> 8U) & 0xFFU, part, sizeof(part));
    desktop_str_append(buf, cap, part);
    desktop_str_append(buf, cap, ".");
    desktop_u64_to_dec(ip & 0xFFU, part, sizeof(part));
    desktop_str_append(buf, cap, part);
}

void desktop_mac_to_str(const uint8_t mac[6], char *buf, size_t cap) {
    buf[0] = '\0';
    char hx[4];
    for (uint32_t m = 0U; m < 6U; m++) {
        desktop_u8_to_hex2(mac[m], hx, sizeof(hx));
        desktop_str_append(buf, cap, hx);
        if (m < 5U) {
            desktop_str_append(buf, cap, ":");
        }
    }
}

bool desktop_point_in_rect(int32_t px, int32_t py, int32_t rx, int32_t ry, int32_t rw, int32_t rh) {
    return (px >= rx && px < (rx + rw) && py >= ry && py < (ry + rh));
}

void desktop_resolve_vfs_path(const char *cwd, const char *input, char *out, size_t cap) {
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
            desktop_str_append(raw, sizeof(raw), "/");
        }
        desktop_str_append(raw, sizeof(raw), input);
    }

    size_t rlen = user_strlen(raw);
    while (rlen > 1U && raw[rlen - 1U] == '/') {
        raw[--rlen] = '\0';
    }
    (void)user_strcpy_bounded(out, raw, cap);
}

void wm_cursor_restore(DesktopState *st) {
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

void wm_cursor_draw(DesktopState *st) {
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

void wm_move_cursor(DesktopState *st, int32_t new_x, int32_t new_y) {
    if (st == NULL) {
        return;
    }
    int32_t old_x = st->cursor_x;
    int32_t old_y = st->cursor_y;
    bool had_saved = st->cursor_saved;

    wm_cursor_restore(st);
    st->cursor_x = new_x;
    st->cursor_y = new_y;
    wm_cursor_draw(st);

    if (!had_saved) {
        gfx_present_rect(&st->gfx, st->cursor_x, st->cursor_y, CURSOR_W, CURSOR_H);
        return;
    }

    int32_t ux0 = (old_x < st->cursor_x) ? old_x : st->cursor_x;
    int32_t uy0 = (old_y < st->cursor_y) ? old_y : st->cursor_y;
    int32_t ux1 = ((old_x + CURSOR_W) > (st->cursor_x + CURSOR_W)) ? (old_x + CURSOR_W) : (st->cursor_x + CURSOR_W);
    int32_t uy1 = ((old_y + CURSOR_H) > (st->cursor_y + CURSOR_H)) ? (old_y + CURSOR_H) : (st->cursor_y + CURSOR_H);
    if ((ux1 - ux0) <= (CURSOR_W * 4) && (uy1 - uy0) <= (CURSOR_H * 4)) {
        gfx_present_rect(&st->gfx, ux0, uy0, ux1 - ux0, uy1 - uy0);
    } else {
        gfx_present_rect(&st->gfx, old_x, old_y, CURSOR_W, CURSOR_H);
        gfx_present_rect(&st->gfx, st->cursor_x, st->cursor_y, CURSOR_W, CURSOR_H);
    }
}

void wm_refresh_rtc_cache(DesktopState *st, bool force) {
    if (st == NULL) {
        return;
    }
    DosMemInfo mi;
    user_memzero(&mi, sizeof(mi));
    uint64_t now_ms = st->cached_rtc_ms + 900ULL;
    if (dos_meminfo(&mi) == SYSCALL_OK) {
        now_ms = mi.uptime_ms;
    }
    if (!force && st->cached_rtc[0] != '\0' && now_ms < (st->cached_rtc_ms + 900ULL)) {
        return;
    }

    DosRtcTime rt;
    user_memzero(&rt, sizeof(rt));
    if (dos_rtc_time(&rt) == SYSCALL_OK) {
        char n[8];
        st->cached_rtc[0] = '\0';
        desktop_u64_to_dec2(rt.hour, n, sizeof(n));
        desktop_str_append(st->cached_rtc, sizeof(st->cached_rtc), n);
        desktop_str_append(st->cached_rtc, sizeof(st->cached_rtc), ":");
        desktop_u64_to_dec2(rt.minute, n, sizeof(n));
        desktop_str_append(st->cached_rtc, sizeof(st->cached_rtc), n);
        desktop_str_append(st->cached_rtc, sizeof(st->cached_rtc), ":");
        desktop_u64_to_dec2(rt.second, n, sizeof(n));
        desktop_str_append(st->cached_rtc, sizeof(st->cached_rtc), n);
        desktop_str_append(st->cached_rtc, sizeof(st->cached_rtc), " UTC");
        st->cached_rtc_ms = now_ms;
    }
}

bool wm_poll_coalesced_event(DesktopState *st,
                             DosInputEvent *out_ev,
                             uint64_t timeout_ms,
                             DosInputEvent *pending_ev,
                             bool *has_pending) {
    if (out_ev == NULL || pending_ev == NULL || has_pending == NULL) {
        return false;
    }
    if (*has_pending) {
        *out_ev = *pending_ev;
        *has_pending = false;
    } else {
        user_memzero(out_ev, sizeof(*out_ev));
        if (dos_input_poll(out_ev, timeout_ms) <= 0LL) {
            return false;
        }
    }

    if (out_ev->type == DOS_INPUT_MOUSE_MOVE) {
        DosInputEvent next_ev;
        user_memzero(&next_ev, sizeof(next_ev));
        for (uint32_t drain = 0U; drain < 64U && dos_input_poll(&next_ev, 0ULL) > 0LL; drain++) {
            if (next_ev.type == DOS_INPUT_MOUSE_MOVE) {
                *out_ev = next_ev;
                if (st != NULL) {
                    st->routed_events++;
                }
            } else {
                *pending_ev = next_ev;
                *has_pending = true;
                break;
            }
            user_memzero(&next_ev, sizeof(next_ev));
        }
    }
    return true;
}

void wm_draw_folder_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale) {
    uint32_t tab = gfx_rgb(s, 217U, 119U, 6U);
    uint32_t body = gfx_rgb(s, 251U, 191U, 36U);
    uint32_t edge = gfx_rgb(s, 146U, 64U, 14U);
    if (scale == 1) {
        gfx_fill_rect(s, x + 1, y + 1, 5, 3, tab);
        gfx_fill_rect(s, x + 1, y + 3, 12, 8, body);
        gfx_draw_rect(s, x + 1, y + 3, 12, 8, edge);
    } else {
        gfx_fill_rect(s, x + 2, y + 2, 12, 5, tab);
        gfx_fill_rect(s, x + 2, y + 6, 28, 18, body);
        gfx_draw_rect(s, x + 2, y + 6, 28, 18, edge);
        gfx_draw_line(s, x + 3, y + 8, x + 28, y + 8, gfx_rgb(s, 253U, 230U, 138U));
    }
}

void wm_draw_elf_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale) {
    uint32_t bg = gfx_rgb(s, 16U, 42U, 44U);
    uint32_t bar = gfx_rgb(s, 16U, 185U, 129U);
    uint32_t border = gfx_rgb(s, 52U, 211U, 153U);
    if (scale == 1) {
        gfx_fill_rect(s, x + 1, y + 1, 12, 10, bg);
        gfx_fill_rect(s, x + 1, y + 1, 12, 3, bar);
        gfx_draw_rect(s, x + 1, y + 1, 12, 10, border);
    } else {
        gfx_fill_rect(s, x + 2, y + 2, 28, 22, bg);
        gfx_fill_rect(s, x + 2, y + 2, 28, 6, bar);
        gfx_draw_rect(s, x + 2, y + 2, 28, 22, border);
        gfx_draw_text(s, x + 6, y + 12, "ELF", border, bg, false, 1);
    }
}

void wm_draw_doc_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale) {
    uint32_t bg = gfx_rgb(s, 226U, 232U, 240U);
    uint32_t line_col = gfx_rgb(s, 100U, 116U, 139U);
    uint32_t edge = gfx_rgb(s, 148U, 163U, 184U);
    if (scale == 1) {
        gfx_fill_rect(s, x + 2, y + 1, 10, 11, bg);
        gfx_draw_rect(s, x + 2, y + 1, 10, 11, edge);
        gfx_draw_line(s, x + 4, y + 4, x + 9, y + 4, line_col);
        gfx_draw_line(s, x + 4, y + 7, x + 9, y + 7, line_col);
    } else {
        gfx_fill_rect(s, x + 5, y + 2, 22, 24, bg);
        gfx_draw_rect(s, x + 5, y + 2, 22, 24, edge);
        gfx_draw_line(s, x + 9, y + 8, x + 22, y + 8, line_col);
        gfx_draw_line(s, x + 9, y + 13, x + 22, y + 13, line_col);
        gfx_draw_line(s, x + 9, y + 18, x + 18, y + 18, line_col);
    }
}

static void draw_term_icon(DosGfxSurface *s, int32_t x, int32_t y) {
    uint32_t bg = gfx_rgb(s, 10U, 15U, 24U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t edge = gfx_rgb(s, 96U, 165U, 250U);
    gfx_fill_rect(s, x + 2, y + 2, 28, 22, bg);
    gfx_draw_rect(s, x + 2, y + 2, 28, 22, edge);
    gfx_draw_text(s, x + 6, y + 9, ">_", green, bg, false, 1);
}

static void draw_mon_icon(DosGfxSurface *s, int32_t x, int32_t y) {
    uint32_t bg = gfx_rgb(s, 15U, 23U, 42U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    gfx_fill_rect(s, x + 2, y + 2, 28, 22, bg);
    gfx_draw_rect(s, x + 2, y + 2, 28, 22, cyan);
    gfx_draw_line(s, x + 5, y + 17, x + 11, y + 11, green);
    gfx_draw_line(s, x + 11, y + 11, x + 16, y + 15, green);
    gfx_draw_line(s, x + 16, y + 15, x + 24, y + 7, cyan);
}

static void draw_net_icon(DosGfxSurface *s, int32_t x, int32_t y) {
    uint32_t bg = gfx_rgb(s, 16U, 30U, 48U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    gfx_fill_rect(s, x + 2, y + 2, 28, 22, bg);
    gfx_draw_rect(s, x + 2, y + 2, 28, 22, gfx_rgb(s, 74U, 222U, 128U));
    gfx_draw_circle(s, x + 16, y + 13, 7, cyan);
    gfx_draw_line(s, x + 9, y + 13, x + 23, y + 13, cyan);
    gfx_draw_line(s, x + 16, y + 6, x + 16, y + 20, cyan);
}

static void draw_editor_icon(DosGfxSurface *s, int32_t x, int32_t y) {
    uint32_t bg = gfx_rgb(s, 24U, 34U, 52U);
    uint32_t gold = gfx_rgb(s, 251U, 191U, 36U);
    uint32_t line_col = gfx_rgb(s, 148U, 163U, 184U);
    gfx_fill_rect(s, x + 4, y + 1, 24, 24, bg);
    gfx_draw_rect(s, x + 4, y + 1, 24, 24, gold);
    gfx_draw_line(s, x + 8, y + 7, x + 23, y + 7, gold);
    gfx_draw_line(s, x + 8, y + 12, x + 23, y + 12, line_col);
    gfx_draw_line(s, x + 8, y + 17, x + 18, y + 17, line_col);
}

static void draw_calc_icon(DosGfxSurface *s, int32_t x, int32_t y) {
    uint32_t bg = gfx_rgb(s, 16U, 42U, 44U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    gfx_fill_rect(s, x + 4, y + 1, 24, 24, bg);
    gfx_draw_rect(s, x + 4, y + 1, 24, 24, cyan);
    gfx_fill_rect(s, x + 7, y + 4, 18, 5, gfx_rgb(s, 10U, 16U, 24U));
    gfx_draw_text(s, x + 8, y + 13, "+-", green, bg, false, 1);
}

static void draw_window(DesktopState *st, uint32_t win_idx) {
    const WmWindow *win = &st->windows[win_idx];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    bool active = (win_idx == st->active_window);

    uint32_t bg = gfx_rgb(s, 20U, 27U, 38U);
    uint32_t title_bg = active ? gfx_rgb(s, 30U, 88U, 158U) : gfx_rgb(s, 42U, 51U, 66U);
    uint32_t border = active ? gfx_rgb(s, 96U, 175U, 250U) : gfx_rgb(s, 68U, 80U, 98U);

    gfx_fill_rect(s, win->x + 4, win->y + 4, win->w, win->h, gfx_rgb(s, 7U, 10U, 16U));
    gfx_fill_rect(s, win->x, win->y, win->w, win->h, bg);
    gfx_fill_rect(s, win->x, win->y, win->w, WM_TITLEBAR_HEIGHT, title_bg);
    gfx_draw_rect(s, win->x, win->y, win->w, win->h, border);
    gfx_draw_text(s, win->x + 12, win->y + 10, win->title, gfx_rgb(s, 248U, 250U, 252U), title_bg, false, 1);

    /* Maximize / Restore Button ([+] / [-]) */
    int32_t mx = win->x + win->w - 48;
    int32_t cy = win->y + 4;
    gfx_fill_rect(s, mx, cy, 20, 20, gfx_rgb(s, 44U, 64U, 96U));
    gfx_draw_rect(s, mx, cy, 20, 20, gfx_rgb(s, 148U, 163U, 184U));
    gfx_draw_text(s, mx + 6, cy + 6, win->maximized ? "o" : "+", gfx_rgb(s, 255U, 255U, 255U), title_bg, false, 1);

    /* Close Button ([X]) */
    int32_t cx = win->x + win->w - 24;
    gfx_fill_rect(s, cx, cy, 20, 20, gfx_rgb(s, 186U, 58U, 66U));
    gfx_draw_text(s, cx + 6, cy + 6, "X", gfx_rgb(s, 255U, 255U, 255U), title_bg, false, 1);

    if (win_idx == 0U) {
        draw_terminal_interior(st);
    } else if (win_idx == 1U) {
        draw_sysmon_interior(st);
    } else if (win_idx == 2U) {
        draw_files_interior(st);
    } else if (win_idx == 3U) {
        draw_network_interior(st);
    } else if (win_idx == 4U) {
        draw_editor_interior(st);
    } else {
        draw_calculator_interior(st);
    }

    /* Bottom-Right Resize Grip */
    if (!win->maximized) {
        uint32_t grip = active ? gfx_rgb(s, 148U, 197U, 255U) : gfx_rgb(s, 100U, 116U, 139U);
        int32_t gx1 = win->x + win->w - 3;
        int32_t gy1 = win->y + win->h - 3;
        gfx_draw_line(s, gx1 - 10, gy1, gx1, gy1 - 10, grip);
        gfx_draw_line(s, gx1 - 6, gy1, gx1, gy1 - 6, grip);
        gfx_draw_line(s, gx1 - 2, gy1, gx1, gy1 - 2, grip);
    }
}

static void wm_render_desktop_scene(DesktopState *st) {
    wm_cursor_restore(st);
    DosGfxSurface *s = &st->gfx;
    int32_t fb_w = (int32_t)s->fb.width;
    int32_t fb_h = (int32_t)s->fb.height;

    uint32_t desktop_bg = gfx_rgb(s, 13U, 20U, 31U);
    uint32_t bar_bg = gfx_rgb(s, 10U, 15U, 23U);
    uint32_t white = gfx_rgb(s, 241U, 245U, 249U);
    uint32_t muted = gfx_rgb(s, 148U, 163U, 184U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t gold = gfx_rgb(s, 251U, 191U, 36U);
    uint32_t accent = gfx_rgb(s, 56U, 118U, 192U);

    gfx_fill_rect(s, 0, 0, fb_w, fb_h, desktop_bg);
    gfx_fill_rect(s, 0, TOP_BAR_HEIGHT, fb_w, 60, gfx_rgb(s, 16U, 25U, 38U));

    gfx_draw_text(s, fb_w - 220, fb_h - 82, "DURGONIX OS V1  |  DFS V1", gfx_rgb(s, 48U, 66U, 92U), desktop_bg, false, 1);

    for (uint32_t ic = 0U; ic < DESKTOP_ICON_COUNT; ic++) {
        const DesktopIcon *di = &st->icons[ic];
        if ((int32_t)ic == st->selected_icon) {
            gfx_fill_rect(s, di->x, di->y, di->w, di->h, gfx_rgb(s, 24U, 42U, 68U));
            gfx_draw_rect(s, di->x, di->y, di->w, di->h, cyan);
        }
        int32_t ico_x = di->x + ((di->w - 32) / 2);
        int32_t ico_y = di->y + 10;
        if (ic == 0U) {
            wm_draw_folder_icon(s, ico_x, ico_y, 2);
        } else if (ic == 1U) {
            draw_term_icon(s, ico_x, ico_y);
        } else if (ic == 2U) {
            draw_mon_icon(s, ico_x, ico_y);
        } else if (ic == 3U) {
            draw_net_icon(s, ico_x, ico_y);
        } else if (ic == 4U) {
            draw_editor_icon(s, ico_x, ico_y);
        } else {
            draw_calc_icon(s, ico_x, ico_y);
        }
        int32_t lbl_x = di->x + ((di->w - ((int32_t)user_strlen(di->label) * 8)) / 2);
        gfx_draw_text(s, lbl_x, di->y + 46, di->label, white, desktop_bg, false, 1);
    }

    gfx_fill_rect(s, 0, 0, fb_w, TOP_BAR_HEIGHT, bar_bg);
    gfx_draw_line(s, 0, TOP_BAR_HEIGHT, fb_w - 1, TOP_BAR_HEIGHT, accent);

    gfx_fill_rect(s, 10, 5, 134, 24, gfx_rgb(s, 30U, 88U, 158U));
    gfx_draw_text(s, 18, 13, "DURGONIX OS V1", white, bar_bg, false, 1);

    char sess_lbl[40];
    (void)user_strcpy_bounded(sess_lbl, "User: ", sizeof(sess_lbl));
    desktop_str_append(sess_lbl, sizeof(sess_lbl), st->logged_in_user);
    gfx_draw_text(s, 158, 13, sess_lbl, cyan, bar_bg, false, 1);

    gfx_draw_text(s, fb_w - 420, 13,
                  st->last_net.link_up ? "NET:UP" : "NET:DOWN",
                  st->last_net.link_up ? green : muted, bar_bg, false, 1);

    wm_refresh_rtc_cache(st, false);
    if (st->cached_rtc[0] != '\0') {
        gfx_draw_text(s, fb_w - 348, 13, st->cached_rtc, green, bar_bg, false, 1);
    }

    int32_t lx = TOP_BTN_LOGOUT_X(fb_w);
    gfx_fill_rect(s, lx, 5, TOP_BTN_W_LOGOUT, 24, gfx_rgb(s, 51U, 65U, 85U));
    gfx_draw_rect(s, lx, 5, TOP_BTN_W_LOGOUT, 24, gold);
    gfx_draw_text(s, lx + 10, 13, "Logout", white, bar_bg, false, 1);

    int32_t rx = TOP_BTN_REBOOT_X(fb_w);
    gfx_fill_rect(s, rx, 5, TOP_BTN_W_REBOOT, 24, gfx_rgb(s, 120U, 53U, 15U));
    gfx_draw_rect(s, rx, 5, TOP_BTN_W_REBOOT, 24, gold);
    gfx_draw_text(s, rx + 10, 13, "Reboot", white, bar_bg, false, 1);

    int32_t px = TOP_BTN_POWER_X(fb_w);
    gfx_fill_rect(s, px, 5, TOP_BTN_W_POWER, 24, gfx_rgb(s, 153U, 27U, 27U));
    gfx_draw_rect(s, px, 5, TOP_BTN_W_POWER, 24, gfx_rgb(s, 248U, 113U, 113U));
    gfx_draw_text(s, px + 6, 13, "Power Off", white, bar_bg, false, 1);

    for (uint32_t z = 0U; z < WM_WINDOW_COUNT; z++) {
        draw_window(st, st->z_order[z]);
    }

    int32_t dock_bar_w = 708;
    int32_t dock_bar_x = (fb_w - dock_bar_w) / 2;
    int32_t dock_bar_y = fb_h - 62;
    gfx_fill_rect(s, dock_bar_x, dock_bar_y, dock_bar_w, DOCK_BAR_HEIGHT, gfx_rgb(s, 10U, 15U, 23U));
    gfx_draw_rect(s, dock_bar_x, dock_bar_y, dock_bar_w, DOCK_BAR_HEIGHT, accent);
    for (uint32_t d = 0U; d < DOCK_ITEM_COUNT; d++) {
        const DockButton *db = &st->dock[d];
        bool is_open = st->windows[d].open;
        bool lit = (is_open && st->active_window == d);
        uint32_t dbg = lit ? gfx_rgb(s, 37U, 99U, 235U) : gfx_rgb(s, 30U, 41U, 59U);
        gfx_fill_rect(s, db->x, db->y, db->w, db->h, dbg);
        gfx_draw_rect(s, db->x, db->y, db->w, db->h, lit ? cyan : gfx_rgb(s, 92U, 118U, 152U));
        int32_t lbl_x = db->x + ((db->w - ((int32_t)user_strlen(db->label) * 8)) / 2);
        gfx_draw_text(s, lbl_x, db->y + 11, db->label, white, dbg, false, 1);
        if (is_open) {
            gfx_fill_rect(s, db->x + (db->w / 2) - 10, db->y + db->h - 3, 20, 2, lit ? white : green);
        }
    }

    wm_cursor_draw(st);
}

void wm_render_desktop_dirty(DesktopState *st, int32_t rx, int32_t ry, int32_t rw, int32_t rh) {
    wm_render_desktop_scene(st);
    gfx_present_rect(&st->gfx, rx, ry, rw, rh);
}

void wm_render_desktop_full(DesktopState *st) {
    wm_render_desktop_scene(st);
    gfx_present_full(&st->gfx);
}

void wm_bring_to_front(DesktopState *st, uint32_t win_idx) {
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

void wm_toggle_maximize(DesktopState *st, uint32_t win_idx) {
    if (st == NULL || win_idx >= WM_WINDOW_COUNT) {
        return;
    }
    WmWindow *w = &st->windows[win_idx];
    int32_t fb_w = (int32_t)st->gfx.fb.width;
    int32_t fb_h = (int32_t)st->gfx.fb.height;
    if (!w->maximized) {
        w->restore_x = w->x;
        w->restore_y = w->y;
        w->restore_w = w->w;
        w->restore_h = w->h;
        w->x = 12;
        w->y = TOP_BAR_HEIGHT + 6;
        w->w = fb_w - 24;
        w->h = fb_h - TOP_BAR_HEIGHT - 74;
        w->maximized = true;
    } else {
        w->x = w->restore_x;
        w->y = w->restore_y;
        w->w = w->restore_w;
        w->h = w->restore_h;
        w->maximized = false;
    }
}

bool wm_verify_rendered_pixels(const DesktopState *st) {
    uint32_t bg_sample = gfx_get_pixel(&st->gfx, 12, (int32_t)st->gfx.fb.height - 84);
    uint32_t top_sample = gfx_get_pixel(&st->gfx, 16, 13);
    uint32_t term_sample = gfx_get_pixel(&st->gfx, st->windows[0].x + 20, st->windows[0].y + 44);
    if (bg_sample == top_sample && bg_sample == term_sample) {
        return false;
    }
    return true;
}
