#include "DesktopInternal.h"

static uint32_t g_anim_buf[ANIM_STAGE_W * ANIM_STAGE_H];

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

void play_boot_animation(DesktopState *st) {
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

        for (uint32_t a = 0U; a < 64U; a++) {
            int32_t gx = ecx + ((42 * COS64[a]) / 1024);
            int32_t gy = ecy + ((42 * SIN64[a]) / 1024);
            anim_put(gx, gy, track_col);
            anim_put(ecx + ((31 * COS64[a]) / 1024), ecy + ((31 * SIN64[a]) / 1024), track_col);
        }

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

        uint32_t fade_f = (frame < 16U) ? frame : 16U;
        uint32_t diamond_col = anim_lerp_rgb(s, 8U, 12U, 20U, 74U, 222U, 128U, fade_f, 16U);
        anim_draw_line(ecx, ecy - 24, ecx + 24, ecy, diamond_col);
        anim_draw_line(ecx + 24, ecy, ecx, ecy + 24, diamond_col);
        anim_draw_line(ecx, ecy + 24, ecx - 24, ecy, diamond_col);
        anim_draw_line(ecx - 24, ecy, ecx, ecy - 24, diamond_col);

        uint32_t mono_col = anim_lerp_rgb(s, 8U, 12U, 20U, 248U, 250U, 252U, fade_f, 16U);
        anim_draw_text(ecx - 8, ecy - 8, "D", mono_col, 2);

        uint32_t title_fade = (frame < 18U) ? frame : 18U;
        uint32_t title_col = anim_lerp_rgb(s, 8U, 12U, 20U, 240U, 248U, 255U, title_fade, 18U);
        uint32_t sub_col = anim_lerp_rgb(s, 8U, 12U, 20U, 56U, 189U, 248U, title_fade, 18U);
        anim_draw_text((ANIM_STAGE_W - (11 * 24)) / 2, 130, "DURGONIX OS", title_col, 3);
        anim_draw_text((ANIM_STAGE_W - (28 * 8)) / 2, 166, "VERSION 1.0  |  X86_64 UEFI", sub_col, 1);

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

static void draw_login_ui(DesktopState *st,
                          const char *username,
                          size_t pw_len,
                          uint32_t focus_field,
                          const char *err_msg) {
    wm_cursor_restore(st);
    DosGfxSurface *s = &st->gfx;
    int32_t fb_w = (int32_t)s->fb.width;
    int32_t fb_h = (int32_t)s->fb.height;

    uint32_t bg = gfx_rgb(s, 9U, 14U, 23U);
    uint32_t bar_bg = gfx_rgb(s, 11U, 17U, 28U);
    uint32_t card_bg = gfx_rgb(s, 19U, 27U, 41U);
    uint32_t card_border = gfx_rgb(s, 46U, 65U, 94U);
    uint32_t input_bg = gfx_rgb(s, 10U, 15U, 24U);
    uint32_t white = gfx_rgb(s, 241U, 245U, 249U);
    uint32_t muted = gfx_rgb(s, 148U, 163U, 184U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t gold = gfx_rgb(s, 251U, 191U, 36U);
    uint32_t red = gfx_rgb(s, 248U, 113U, 113U);

    gfx_fill_rect(s, 0, 0, fb_w, fb_h, bg);

    gfx_fill_rect(s, 0, 0, fb_w, TOP_BAR_HEIGHT, bar_bg);
    gfx_draw_line(s, 0, TOP_BAR_HEIGHT, fb_w - 1, TOP_BAR_HEIGHT, gfx_rgb(s, 42U, 88U, 148U));
    gfx_draw_text(s, 16, 13, "DURGONIX OS V1  |  User Authentication", muted, bar_bg, false, 1);

    DosRtcTime rt;
    user_memzero(&rt, sizeof(rt));
    if (dos_rtc_time(&rt) == SYSCALL_OK) {
        char clk[24];
        char n[8];
        clk[0] = '\0';
        desktop_u64_to_dec2(rt.hour, n, sizeof(n)); desktop_str_append(clk, sizeof(clk), n); desktop_str_append(clk, sizeof(clk), ":");
        desktop_u64_to_dec2(rt.minute, n, sizeof(n)); desktop_str_append(clk, sizeof(clk), n); desktop_str_append(clk, sizeof(clk), ":");
        desktop_u64_to_dec2(rt.second, n, sizeof(n)); desktop_str_append(clk, sizeof(clk), n); desktop_str_append(clk, sizeof(clk), " UTC");
        gfx_draw_text(s, fb_w - 294, 13, clk, green, bar_bg, false, 1);
    }

    gfx_fill_rect(s, fb_w - 184, 5, 76, 24, gfx_rgb(s, 120U, 53U, 15U));
    gfx_draw_rect(s, fb_w - 184, 5, 76, 24, gold);
    gfx_draw_text(s, fb_w - 170, 13, "Reboot", white, bar_bg, false, 1);

    gfx_fill_rect(s, fb_w - 100, 5, 90, 24, gfx_rgb(s, 153U, 27U, 27U));
    gfx_draw_rect(s, fb_w - 100, 5, 90, 24, red);
    gfx_draw_text(s, fb_w - 91, 13, "Power Off", white, bar_bg, false, 1);

    int32_t card_w = 420;
    int32_t card_h = 336;
    int32_t cx = (fb_w - card_w) / 2;
    int32_t cy = (fb_h - card_h) / 2;

    gfx_fill_rect(s, cx + 6, cy + 6, card_w, card_h, gfx_rgb(s, 4U, 6U, 10U));
    gfx_fill_rect(s, cx, cy, card_w, card_h, card_bg);
    gfx_fill_rect(s, cx, cy, card_w, 4, cyan);
    gfx_draw_rect(s, cx, cy, card_w, card_h, card_border);

    gfx_draw_circle(s, cx + (card_w / 2), cy + 44, 22, cyan);
    gfx_draw_text(s, cx + (card_w / 2) - 8, cy + 36, "D", white, card_bg, false, 2);
    gfx_draw_text(s, cx + 92, cy + 78, "Sign In To Durgonix OS", white, card_bg, false, 1);

    int32_t fx = cx + 36;
    int32_t fw = card_w - 72;
    gfx_draw_text(s, fx, cy + 108, "Username", muted, card_bg, false, 1);
    gfx_fill_rect(s, fx, cy + 122, fw, 28, input_bg);
    gfx_draw_rect(s, fx, cy + 122, fw, 28, (focus_field == 0U) ? cyan : card_border);
    gfx_draw_text(s, fx + 10, cy + 132, username, white, input_bg, false, 1);
    if (focus_field == 0U) {
        int32_t ucar = fx + 10 + ((int32_t)user_strlen(username) * 8);
        gfx_fill_rect(s, ucar + 2, cy + 130, 6, 12, green);
    }

    gfx_draw_text(s, fx, cy + 162, "Password", muted, card_bg, false, 1);
    gfx_fill_rect(s, fx, cy + 176, fw, 28, input_bg);
    gfx_draw_rect(s, fx, cy + 176, fw, 28, (focus_field == 1U) ? cyan : card_border);
    char stars[32];
    size_t slen = (pw_len < 30U) ? pw_len : 30U;
    for (size_t k = 0U; k < slen; k++) {
        stars[k] = '*';
    }
    stars[slen] = '\0';
    gfx_draw_text(s, fx + 10, cy + 186, stars, white, input_bg, false, 1);
    if (focus_field == 1U) {
        int32_t pcar = fx + 10 + ((int32_t)slen * 8);
        gfx_fill_rect(s, pcar + 2, cy + 184, 6, 12, green);
    }

    if (err_msg != NULL && err_msg[0] != '\0') {
        gfx_draw_text(s, fx, cy + 216, err_msg, red, card_bg, false, 1);
    } else {
        gfx_draw_text(s, fx, cy + 216, "Press Enter Or Click Sign In", muted, card_bg, false, 1);
    }

    gfx_fill_rect(s, fx, cy + 244, 166, 32, gfx_rgb(s, 37U, 99U, 235U));
    gfx_draw_rect(s, fx, cy + 244, 166, 32, cyan);
    gfx_draw_text(s, fx + 54, cy + 256, "Sign In", white, card_bg, false, 1);

    gfx_fill_rect(s, fx + 182, cy + 244, 166, 32, gfx_rgb(s, 30U, 41U, 59U));
    gfx_draw_rect(s, fx + 182, cy + 244, 166, 32, card_border);
    gfx_draw_text(s, fx + 218, cy + 256, "Guest Login", muted, card_bg, false, 1);

    gfx_draw_text(s, cx + 68, cy + 298, "Accounts: admin | user | guest", muted, card_bg, false, 1);

    wm_cursor_draw(st);
}

static bool validate_login_credentials(const char *username, const char *password) {
    if (user_strcmp(username, "guest") == 0) {
        return true;
    }
    return ((user_strcmp(username, "admin") == 0 || user_strcmp(username, "user") == 0) &&
            user_strcmp(password, "dos") == 0);
}

void play_login_screen(DesktopState *st) {
    char username[24];
    char password[32];
    size_t ulen = 5U;
    size_t plen = 0U;
    uint32_t focus_field = 1U;
    char err_msg[56];

    (void)user_strcpy_bounded(username, "admin", sizeof(username));
    user_memzero(password, sizeof(password));
    err_msg[0] = '\0';

    st->cursor_saved = false;
    user_println("[DOS DESKTOP] Login Screen Ready");
    draw_login_ui(st, username, plen, focus_field, err_msg);

    for (;;) {
        DosInputEvent ev;
        user_memzero(&ev, sizeof(ev));
        if (dos_input_poll(&ev, 50ULL) <= 0LL) {
            continue;
        }

        if (ev.type == DOS_INPUT_MOUSE_MOVE) {
            wm_cursor_restore(st);
            st->cursor_x = ev.x;
            st->cursor_y = ev.y;
            wm_cursor_draw(st);
            continue;
        }

        int32_t fb_w = (int32_t)st->gfx.fb.width;
        int32_t fb_h = (int32_t)st->gfx.fb.height;
        int32_t cx = (fb_w - 420) / 2;
        int32_t cy = (fb_h - 336) / 2;
        int32_t fx = cx + 36;

        if (ev.type == DOS_INPUT_MOUSE_BUTTON && ev.pressed != 0U) {
            st->cursor_x = ev.x;
            st->cursor_y = ev.y;

            if (desktop_point_in_rect(ev.x, ev.y, fb_w - 184, 5, 76, 24)) {
                user_memzero(password, sizeof(password));
                dos_reboot();
            }
            if (desktop_point_in_rect(ev.x, ev.y, fb_w - 100, 5, 90, 24)) {
                user_memzero(password, sizeof(password));
                dos_poweroff();
            }

            if (desktop_point_in_rect(ev.x, ev.y, fx, cy + 122, 348, 28)) {
                focus_field = 0U;
                draw_login_ui(st, username, plen, focus_field, err_msg);
                continue;
            }
            if (desktop_point_in_rect(ev.x, ev.y, fx, cy + 176, 348, 28)) {
                focus_field = 1U;
                draw_login_ui(st, username, plen, focus_field, err_msg);
                continue;
            }
            if (desktop_point_in_rect(ev.x, ev.y, fx + 182, cy + 244, 166, 32)) {
                user_memzero(password, sizeof(password));
                (void)user_strcpy_bounded(st->logged_in_user, "guest", sizeof(st->logged_in_user));
                user_println("[DOS DESKTOP] User Authenticated: guest");
                return;
            }
            if (desktop_point_in_rect(ev.x, ev.y, fx, cy + 244, 166, 32)) {
                if (validate_login_credentials(username, password)) {
                    user_memzero(password, sizeof(password));
                    (void)user_strcpy_bounded(st->logged_in_user, username, sizeof(st->logged_in_user));
                    (void)user_print("[DOS DESKTOP] User Authenticated: ");
                    user_println(st->logged_in_user);
                    return;
                }
                user_memzero(password, sizeof(password));
                plen = 0U;
                (void)user_strcpy_bounded(err_msg, "Invalid Username Or Password", sizeof(err_msg));
                draw_login_ui(st, username, plen, focus_field, err_msg);
                continue;
            }
        }

        if (ev.type == DOS_INPUT_KEY && ev.pressed != 0U) {
            char ch = (char)ev.ascii;
            if (ch == '\t') {
                focus_field = (focus_field == 0U) ? 1U : 0U;
                draw_login_ui(st, username, plen, focus_field, err_msg);
            } else if (ch == '\n') {
                if (validate_login_credentials(username, password)) {
                    user_memzero(password, sizeof(password));
                    (void)user_strcpy_bounded(st->logged_in_user, username, sizeof(st->logged_in_user));
                    (void)user_print("[DOS DESKTOP] User Authenticated: ");
                    user_println(st->logged_in_user);
                    return;
                }
                user_memzero(password, sizeof(password));
                plen = 0U;
                (void)user_strcpy_bounded(err_msg, "Invalid Username Or Password", sizeof(err_msg));
                draw_login_ui(st, username, plen, focus_field, err_msg);
            } else if (ch == '\b' || ev.ascii == 0x7FU) {
                if (focus_field == 0U && ulen > 0U) {
                    username[--ulen] = '\0';
                } else if (focus_field == 1U && plen > 0U) {
                    password[--plen] = '\0';
                }
                draw_login_ui(st, username, plen, focus_field, err_msg);
            } else if (ev.ascii >= 0x20U && ev.ascii <= 0x7EU) {
                err_msg[0] = '\0';
                if (focus_field == 0U && (ulen + 1U) < sizeof(username)) {
                    username[ulen++] = ch;
                    username[ulen] = '\0';
                } else if (focus_field == 1U && (plen + 1U) < sizeof(password)) {
                    password[plen++] = ch;
                    password[plen] = '\0';
                }
                draw_login_ui(st, username, plen, focus_field, err_msg);
            }
        }
    }
}
