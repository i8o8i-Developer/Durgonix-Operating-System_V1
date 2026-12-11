#include "DesktopInternal.h"

static void u64_to_hex(uint64_t val, char *buf, size_t cap) {
    static const char HEX[] = "0123456789ABCDEF";
    char tmp[20];
    size_t n = 0U;
    if (val == 0ULL) {
        tmp[n++] = '0';
    } else {
        while (val > 0ULL && n < sizeof(tmp)) {
            tmp[n++] = HEX[val & 0x0FULL];
            val >>= 4U;
        }
    }
    size_t out = 0U;
    if (cap > 2U) {
        buf[out++] = '0';
        buf[out++] = 'x';
    }
    while (n > 0U && (out + 1U) < cap) {
        buf[out++] = tmp[--n];
    }
    if (cap > 0U) {
        buf[out] = '\0';
    }
}

static int64_t parse_calc_display(const char *s) {
    if (s == NULL || s[0] == '\0') {
        return 0LL;
    }
    bool neg = false;
    size_t i = 0U;
    if (s[0] == '-') {
        neg = true;
        i = 1U;
    }
    int64_t acc = 0LL;
    while (s[i] >= '0' && s[i] <= '9') {
        acc = (acc * 10LL) + (int64_t)(s[i] - '0');
        i++;
    }
    return neg ? -acc : acc;
}

static void set_calc_value(DesktopState *st, int64_t val) {
    desktop_i64_to_dec(val, st->calc_display, sizeof(st->calc_display));
}

static bool eval_pending_op(DesktopState *st, int64_t rhs, int64_t *out_res) {
    if (st->calc_op == '+') {
        *out_res = st->calc_accum + rhs;
    } else if (st->calc_op == '-') {
        *out_res = st->calc_accum - rhs;
    } else if (st->calc_op == '*') {
        *out_res = st->calc_accum * rhs;
    } else if (st->calc_op == '/') {
        if (rhs == 0LL) {
            return false;
        }
        *out_res = st->calc_accum / rhs;
    } else if (st->calc_op == '%') {
        if (rhs == 0LL) {
            return false;
        }
        *out_res = st->calc_accum % rhs;
    } else {
        *out_res = rhs;
    }
    return true;
}

static void calc_press_action(DesktopState *st, const char *btn) {
    if (user_strcmp(btn, "C") == 0) {
        calc_init(st);
        return;
    }
    if (st->calc_error) {
        calc_init(st);
    }

    if (btn[0] >= '0' && btn[0] <= '9' && btn[1] == '\0') {
        if (st->calc_fresh || user_strcmp(st->calc_display, "0") == 0) {
            st->calc_display[0] = btn[0];
            st->calc_display[1] = '\0';
            st->calc_fresh = false;
        } else if ((user_strlen(st->calc_display) + 1U) < 18U) {
            desktop_str_append(st->calc_display, sizeof(st->calc_display), btn);
        }
        return;
    }

    if (user_strcmp(btn, "DEL") == 0) {
        size_t len = user_strlen(st->calc_display);
        if (len <= 1U || (len == 2U && st->calc_display[0] == '-')) {
            (void)user_strcpy_bounded(st->calc_display, "0", sizeof(st->calc_display));
            st->calc_fresh = true;
        } else {
            st->calc_display[len - 1U] = '\0';
        }
        return;
    }

    if (user_strcmp(btn, "+/-") == 0) {
        int64_t cur = parse_calc_display(st->calc_display);
        set_calc_value(st, -cur);
        return;
    }

    if (btn[0] == '+' || btn[0] == '-' || btn[0] == '*' || btn[0] == '/' || btn[0] == '%') {
        int64_t cur = parse_calc_display(st->calc_display);
        if (st->calc_op != '\0' && !st->calc_fresh) {
            int64_t res = 0LL;
            if (!eval_pending_op(st, cur, &res)) {
                st->calc_error = true;
                (void)user_strcpy_bounded(st->calc_display, "Div By Zero", sizeof(st->calc_display));
                return;
            }
            st->calc_accum = res;
            set_calc_value(st, res);
        } else {
            st->calc_accum = cur;
        }
        st->calc_op = btn[0];
        st->calc_fresh = true;

        char op_str[4] = {' ', btn[0], ' ', '\0'};
        desktop_i64_to_dec(st->calc_accum, st->calc_expr, sizeof(st->calc_expr));
        desktop_str_append(st->calc_expr, sizeof(st->calc_expr), op_str);
        return;
    }

    if (user_strcmp(btn, "=") == 0) {
        int64_t cur = parse_calc_display(st->calc_display);
        int64_t res = 0LL;
        if (!eval_pending_op(st, cur, &res)) {
            st->calc_error = true;
            (void)user_strcpy_bounded(st->calc_display, "Div By Zero", sizeof(st->calc_display));
            return;
        }
        st->calc_expr[0] = '\0';
        st->calc_op = '\0';
        st->calc_accum = res;
        st->calc_fresh = true;
        set_calc_value(st, res);
    }
}

void calc_init(DesktopState *st) {
    (void)user_strcpy_bounded(st->calc_display, "0", sizeof(st->calc_display));
    st->calc_expr[0] = '\0';
    st->calc_accum = 0LL;
    st->calc_op = '\0';
    st->calc_fresh = true;
    st->calc_error = false;
}

static const char *CALC_KEYS[5][4] = {
    {"C",   "DEL", "%", "/"},
    {"7",   "8",   "9", "*"},
    {"4",   "5",   "6", "-"},
    {"1",   "2",   "3", "+"},
    {"+/-", "0",   "=", "="}
};

void calc_handle_click(DesktopState *st, int32_t ex, int32_t ey) {
    const WmWindow *win = &st->windows[5];
    int32_t ix = win->x + 12;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 8;
    int32_t iw = win->w - 24;
    int32_t ih = win->h - WM_TITLEBAR_HEIGHT - 16;

    int32_t disp_h = 68;
    int32_t grid_y = iy + disp_h + 10;
    int32_t grid_h = ih - disp_h - 10;
    int32_t gap = 6;
    int32_t cell_w = (iw - (3 * gap)) / 4;
    int32_t cell_h = (grid_h - (4 * gap)) / 5;
    if (cell_w < 24 || cell_h < 18) {
        return;
    }

    for (int32_t r = 0; r < 5; r++) {
        for (int32_t c = 0; c < 4; c++) {
            if (r == 4 && c == 3) {
                continue; /* '=' Spans Columns 2 & 3 In Bottom Row */
            }
            int32_t bx = ix + (c * (cell_w + gap));
            int32_t by = grid_y + (r * (cell_h + gap));
            int32_t bw = (r == 4 && c == 2) ? ((cell_w * 2) + gap) : cell_w;
            if (desktop_point_in_rect(ex, ey, bx, by, bw, cell_h)) {
                calc_press_action(st, CALC_KEYS[r][c]);
                return;
            }
        }
    }
}

void calc_handle_key(DesktopState *st, uint8_t ascii) {
    char ch = (char)ascii;
    if (ch >= '0' && ch <= '9') {
        char buf[2] = {ch, '\0'};
        calc_press_action(st, buf);
    } else if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '%') {
        char buf[2] = {ch, '\0'};
        calc_press_action(st, buf);
    } else if (ch == '\n' || ch == '=') {
        calc_press_action(st, "=");
    } else if (ch == '\b' || ascii == 0x7FU) {
        calc_press_action(st, "DEL");
    } else if (ch == 'c' || ch == 'C' || ascii == 27U) {
        calc_press_action(st, "C");
    }
}

void draw_calculator_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[5];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    int32_t ix = win->x + 12;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 8;
    int32_t iw = win->w - 24;
    int32_t ih = win->h - WM_TITLEBAR_HEIGHT - 16;

    uint32_t win_bg = gfx_rgb(s, 20U, 27U, 38U);
    uint32_t disp_bg = gfx_rgb(s, 10U, 14U, 22U);
    uint32_t border = gfx_rgb(s, 42U, 56U, 78U);
    uint32_t num_bg = gfx_rgb(s, 30U, 41U, 59U);
    uint32_t op_bg = gfx_rgb(s, 30U, 88U, 158U);
    uint32_t eq_bg = gfx_rgb(s, 22U, 101U, 52U);
    uint32_t clr_bg = gfx_rgb(s, 127U, 29U, 29U);
    uint32_t white = gfx_rgb(s, 241U, 245U, 249U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t muted = gfx_rgb(s, 148U, 163U, 184U);

    gfx_fill_rect(s, win->x + 4, iy - 4, win->w - 8, win->h - WM_TITLEBAR_HEIGHT - 4, win_bg);

    /* Display Screen */
    int32_t disp_h = 68;
    gfx_fill_rect(s, ix, iy, iw, disp_h, disp_bg);
    gfx_draw_rect(s, ix, iy, iw, disp_h, border);

    if (st->calc_expr[0] != '\0') {
        gfx_draw_text(s, ix + 10, iy + 8, st->calc_expr, muted, disp_bg, false, 1);
    }
    int32_t val_w = (int32_t)user_strlen(st->calc_display) * 16;
    int32_t val_x = ix + iw - 10 - val_w;
    if (val_x < ix + 8) {
        val_x = ix + 8;
    }
    gfx_draw_text(s, val_x, iy + 22, st->calc_display, st->calc_error ? gfx_rgb(s, 248U, 113U, 113U) : white, disp_bg, false, 2);

    if (!st->calc_error) {
        int64_t val = parse_calc_display(st->calc_display);
        char hex_buf[24];
        u64_to_hex((uint64_t)val, hex_buf, sizeof(hex_buf));
        gfx_draw_text(s, ix + 10, iy + 50, hex_buf, cyan, disp_bg, false, 1);
    }

    /* Keypad Grid */
    int32_t grid_y = iy + disp_h + 10;
    int32_t grid_h = ih - disp_h - 10;
    int32_t gap = 6;
    int32_t cell_w = (iw - (3 * gap)) / 4;
    int32_t cell_h = (grid_h - (4 * gap)) / 5;
    if (cell_w < 24 || cell_h < 18) {
        return;
    }

    for (int32_t r = 0; r < 5; r++) {
        for (int32_t c = 0; c < 4; c++) {
            if (r == 4 && c == 3) {
                continue;
            }
            const char *lbl = CALC_KEYS[r][c];
            int32_t bx = ix + (c * (cell_w + gap));
            int32_t by = grid_y + (r * (cell_h + gap));
            int32_t bw = (r == 4 && c == 2) ? ((cell_w * 2) + gap) : cell_w;

            uint32_t kbg = num_bg;
            uint32_t kbd = border;
            if (user_strcmp(lbl, "C") == 0) {
                kbg = clr_bg;
                kbd = gfx_rgb(s, 248U, 113U, 113U);
            } else if (user_strcmp(lbl, "=") == 0) {
                kbg = eq_bg;
                kbd = green;
            } else if (lbl[0] == '+' || lbl[0] == '-' || lbl[0] == '*' || lbl[0] == '/' || lbl[0] == '%') {
                kbg = op_bg;
                kbd = cyan;
            }

            gfx_fill_rect(s, bx, by, bw, cell_h, kbg);
            gfx_draw_rect(s, bx, by, bw, cell_h, kbd);
            int32_t lx = bx + ((bw - ((int32_t)user_strlen(lbl) * 8)) / 2);
            int32_t ly = by + ((cell_h - 8) / 2);
            gfx_draw_text(s, lx, ly, lbl, white, kbg, false, 1);
        }
    }
}
