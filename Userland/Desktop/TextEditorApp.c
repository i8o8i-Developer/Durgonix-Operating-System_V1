#include "DesktopInternal.h"

static void format_new_note_path(uint32_t seq, char *out, size_t cap) {
    char num[12];
    (void)user_strcpy_bounded(out, "/User/Note", cap);
    desktop_u64_to_dec((uint64_t)seq, num, sizeof(num));
    desktop_str_append(out, cap, num);
    desktop_str_append(out, cap, ".txt");
}

void editor_init_default(DesktopState *st) {
    st->editor_new_seq = 1U;
    editor_open_file(st, "/User/Notes.txt");
    if (st->editor_len == 0U && user_strcmp(st->editor_status, "Loaded From DFS V1") != 0) {
        (void)user_strcpy_bounded(st->editor_path, "/User/Notes.txt", sizeof(st->editor_path));
        const char *seed = "Welcome To Durgonix Text Editor!\nType Text And Click Save.\n";
        (void)user_strcpy_bounded(st->editor_buf, seed, sizeof(st->editor_buf));
        st->editor_len = user_strlen(st->editor_buf);
        st->editor_dirty = true;
        (void)user_strcpy_bounded(st->editor_status, "Ready (Click Save To Persist)", sizeof(st->editor_status));
    }
}

void editor_open_file(DesktopState *st, const char *path) {
    if (path == NULL || path[0] == '\0') {
        return;
    }
    (void)user_strcpy_bounded(st->editor_path, path, sizeof(st->editor_path));
    user_memzero(st->editor_buf, sizeof(st->editor_buf));
    int64_t got = dos_fs_read(st->editor_path, st->editor_buf, sizeof(st->editor_buf) - 1U);
    if (got >= 0LL) {
        st->editor_len = (size_t)got;
        st->editor_buf[st->editor_len] = '\0';
        st->editor_dirty = false;
        (void)user_strcpy_bounded(st->editor_status, "Loaded From DFS V1", sizeof(st->editor_status));
    } else {
        st->editor_len = 0U;
        st->editor_buf[0] = '\0';
        st->editor_dirty = true;
        (void)user_strcpy_bounded(st->editor_status, "New File (Unsaved)", sizeof(st->editor_status));
    }
}

void editor_save_file(DesktopState *st) {
    int64_t wrote = dos_fs_write(st->editor_path, st->editor_buf, st->editor_len);
    if (wrote < 0LL) {
        (void)user_strcpy_bounded(st->editor_status, "Error: Save Failed (Check Parent Dir)", sizeof(st->editor_status));
        return;
    }
    st->editor_dirty = false;
    char num[16];
    (void)user_strcpy_bounded(st->editor_status, "Saved ", sizeof(st->editor_status));
    desktop_u64_to_dec((uint64_t)wrote, num, sizeof(num));
    desktop_str_append(st->editor_status, sizeof(st->editor_status), num);
    desktop_str_append(st->editor_status, sizeof(st->editor_status), " Bytes To DFS V1");
    explorer_navigate(st, st->exp_dir, false);
}

void editor_handle_click(DesktopState *st, int32_t ex, int32_t ey) {
    const WmWindow *win = &st->windows[4];
    int32_t ix = win->x + 8;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 6;
    int32_t tb_y = iy;

    if (desktop_point_in_rect(ex, ey, ix, tb_y, 52, 24)) {
        char np[TERM_CWD_MAX];
        format_new_note_path(st->editor_new_seq++, np, sizeof(np));
        editor_open_file(st, np);
    } else if (desktop_point_in_rect(ex, ey, ix + 58, tb_y, 56, 24)) {
        editor_save_file(st);
    } else if (desktop_point_in_rect(ex, ey, ix + 120, tb_y, 68, 24)) {
        editor_open_file(st, st->editor_path);
    } else if (desktop_point_in_rect(ex, ey, ix + 194, tb_y, 60, 24)) {
        user_memzero(st->editor_buf, sizeof(st->editor_buf));
        st->editor_len = 0U;
        st->editor_dirty = true;
        (void)user_strcpy_bounded(st->editor_status, "Buffer Cleared (Unsaved)", sizeof(st->editor_status));
    }
}

void editor_handle_key(DesktopState *st, uint8_t ascii) {
    char ch = (char)ascii;
    if (ch == '\b' || ascii == 0x7FU) {
        if (st->editor_len > 0U) {
            st->editor_buf[--st->editor_len] = '\0';
            st->editor_dirty = true;
            (void)user_strcpy_bounded(st->editor_status, "Modified (Click Save)", sizeof(st->editor_status));
        }
        return;
    }
    if (ch == '\r') {
        ch = '\n';
    }
    if ((ch == '\n' || (ascii >= 0x20U && ascii <= 0x7EU)) &&
        (st->editor_len + 1U) < EDITOR_BUF_MAX) {
        st->editor_buf[st->editor_len++] = ch;
        st->editor_buf[st->editor_len] = '\0';
        st->editor_dirty = true;
        (void)user_strcpy_bounded(st->editor_status, "Modified (Click Save)", sizeof(st->editor_status));
    }
}

void draw_editor_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[4];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    int32_t ix = win->x + 8;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 6;
    int32_t iw = win->w - 16;
    int32_t ih = win->h - WM_TITLEBAR_HEIGHT - 12;

    uint32_t win_bg = gfx_rgb(s, 20U, 27U, 38U);
    uint32_t bar_bg = gfx_rgb(s, 14U, 20U, 29U);
    uint32_t edit_bg = gfx_rgb(s, 9U, 13U, 20U);
    uint32_t border = gfx_rgb(s, 42U, 56U, 78U);
    uint32_t btn_bg = gfx_rgb(s, 30U, 41U, 59U);
    uint32_t white = gfx_rgb(s, 241U, 245U, 249U);
    uint32_t muted = gfx_rgb(s, 148U, 163U, 184U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t gold = gfx_rgb(s, 251U, 191U, 36U);

    gfx_fill_rect(s, win->x + 4, iy - 2, win->w - 8, win->h - WM_TITLEBAR_HEIGHT - 4, win_bg);

    /* Toolbar Row */
    gfx_fill_rect(s, ix, iy, 52, 24, btn_bg);
    gfx_draw_rect(s, ix, iy, 52, 24, border);
    gfx_draw_text(s, ix + 14, iy + 8, "New", white, btn_bg, false, 1);

    gfx_fill_rect(s, ix + 58, iy, 56, 24, gfx_rgb(s, 22U, 101U, 52U));
    gfx_draw_rect(s, ix + 58, iy, 56, 24, green);
    gfx_draw_text(s, ix + 70, iy + 8, "Save", white, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 120, iy, 68, 24, btn_bg);
    gfx_draw_rect(s, ix + 120, iy, 68, 24, cyan);
    gfx_draw_text(s, ix + 130, iy + 8, "Reload", white, btn_bg, false, 1);

    gfx_fill_rect(s, ix + 194, iy, 60, 24, btn_bg);
    gfx_draw_rect(s, ix + 194, iy, 60, 24, border);
    gfx_draw_text(s, ix + 204, iy + 8, "Clear", muted, btn_bg, false, 1);

    /* File Path Pill */
    int32_t px = ix + 260;
    int32_t pw = iw - 260;
    if (pw > 40) {
        gfx_fill_rect(s, px, iy, pw, 24, bar_bg);
        gfx_draw_rect(s, px, iy, pw, 24, border);
        char pvis[48];
        size_t max_p = (size_t)((pw - 16) / 8);
        if (max_p >= sizeof(pvis)) {
            max_p = sizeof(pvis) - 1U;
        }
        (void)user_strcpy_bounded(pvis, st->editor_path, max_p + 1U);
        if (st->editor_dirty && (user_strlen(pvis) + 2U) <= max_p) {
            desktop_str_append(pvis, sizeof(pvis), " *");
        }
        gfx_draw_text(s, px + 8, iy + 8, pvis, gold, bar_bg, false, 1);
    }

    /* Main Text Area */
    int32_t box_y = iy + 30;
    int32_t box_h = ih - 56;
    if (box_h < 40) {
        box_h = 40;
    }
    gfx_fill_rect(s, ix, box_y, iw, box_h, edit_bg);
    gfx_draw_rect(s, ix, box_y, iw, box_h, border);

    int32_t max_cols = (iw > 24) ? ((iw - 16) / 8) : 12;
    int32_t max_rows = (box_h > 20) ? ((box_h - 14) / 14) : 2;
    if (max_cols > 96) {
        max_cols = 96;
    }

    int32_t row = 0;
    int32_t col = 0;
    char line[100];
    int32_t caret_x = ix + 8;
    int32_t caret_y = box_y + 8;

    for (size_t i = 0U; i < st->editor_len && row < max_rows; i++) {
        char ch = st->editor_buf[i];
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n' || col >= max_cols) {
            line[col] = '\0';
            gfx_draw_text(s, ix + 8, box_y + 8 + (row * 14), line, white, edit_bg, false, 1);
            row++;
            col = 0;
            if (ch != '\n' && row < max_rows) {
                line[col++] = ch;
            }
        } else {
            line[col++] = ch;
        }
    }
    if (row < max_rows) {
        line[col] = '\0';
        gfx_draw_text(s, ix + 8, box_y + 8 + (row * 14), line, white, edit_bg, false, 1);
        caret_x = ix + 8 + (col * 8);
        caret_y = box_y + 8 + (row * 14);
        if ((caret_x + 7) < (ix + iw) && (caret_y + 10) < (box_y + box_h)) {
            gfx_fill_rect(s, caret_x, caret_y - 1, 6, 10, green);
        }
    }

    /* Status Bar */
    int32_t sb_y = box_y + box_h + 4;
    gfx_fill_rect(s, ix, sb_y, iw, 20, bar_bg);
    gfx_draw_rect(s, ix, sb_y, iw, 20, border);
    gfx_draw_text(s, ix + 8, sb_y + 6, st->editor_status, cyan, bar_bg, false, 1);
}
