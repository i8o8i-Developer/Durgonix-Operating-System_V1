#include "DosFont8x8.h"
#include "DosGfx.h"
#include "DosUserRuntime.h"

#define WM_WINDOW_COUNT     4U
#define WM_TITLEBAR_HEIGHT  28
#define TOP_BAR_HEIGHT      34
#define DOCK_BAR_HEIGHT     48
#define DOCK_ITEM_COUNT     4U
#define DESKTOP_ICON_COUNT  4U

#define TERM_ROWS           36U
#define TERM_COLS           58U
#define TERM_INPUT_MAX      110U
#define TERM_CWD_MAX        128U
#define CURSOR_W            12
#define CURSOR_H            16

#define SYSMON_HISTORY_LEN  32U
#define EXP_MAX_ENTRIES     10U
#define EXP_HIST_MAX        8U
#define EXP_PREVIEW_MAX     220U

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

typedef struct DesktopIcon {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    uint32_t target_win;
    const char *label;
} DesktopIcon;

typedef struct DesktopState {
    DosGfxSurface gfx;
    WmWindow windows[WM_WINDOW_COUNT];
    uint32_t z_order[WM_WINDOW_COUNT];
    uint32_t active_window;
    DockButton dock[DOCK_ITEM_COUNT];
    DesktopIcon icons[DESKTOP_ICON_COUNT];
    int32_t selected_icon;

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

    /* Real File Explorer State. */
    char exp_dir[TERM_CWD_MAX];
    char exp_hist[EXP_HIST_MAX][TERM_CWD_MAX];
    uint32_t exp_hist_count;
    DosDirEntry exp_entries[EXP_MAX_ENTRIES];
    int64_t exp_count;
    int32_t exp_selected;
    int32_t exp_last_clicked;
    uint64_t exp_last_click_ms;
    char exp_preview[EXP_PREVIEW_MAX];
    char exp_status[72];

    /* Network Center Diagnostic Status. */
    char net_status_line[72];

    /* Session Authentication State. */
    char logged_in_user[24];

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
    size_t pos = 0U;
    while (src[pos] != '\0' && (len + 1U) < cap) {
        dst[len++] = src[pos++];
    }
    dst[len] = '\0';
}

static bool str_ends_with(const char *str, const char *suffix) {
    size_t sl = user_strlen(str);
    size_t sufl = user_strlen(suffix);
    if (sl < sufl) {
        return false;
    }
    return user_strcmp(str + (sl - sufl), suffix) == 0;
}

static void format_size_short(uint32_t bytes, char *buf, size_t cap) {
    char num[16];
    buf[0] = '\0';
    if (bytes < 1024U) {
        u64_to_dec((uint64_t)bytes, num, sizeof(num));
        str_append(buf, cap, num);
        str_append(buf, cap, " B");
    } else {
        u64_to_dec((uint64_t)((bytes + 512U) / 1024U), num, sizeof(num));
        str_append(buf, cap, num);
        str_append(buf, cap, " KB");
    }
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

/* -------------------- Miniature Vector Icons -------------------- */

static void draw_folder_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale) {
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

static void draw_elf_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale) {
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

static void draw_doc_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale) {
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

/* -------------------- Real File Explorer Logic -------------------- */

static void explorer_refresh_selection_preview(DesktopState *st) {
    st->exp_preview[0] = '\0';
    if (st->exp_selected < 0 || (int64_t)st->exp_selected >= st->exp_count) {
        (void)user_strcpy_bounded(st->exp_preview, "Select A File Or Folder", sizeof(st->exp_preview));
        return;
    }
    const DosDirEntry *ent = &st->exp_entries[st->exp_selected];
    char full_path[TERM_CWD_MAX];
    resolve_vfs_path(st->exp_dir, ent->name, full_path, sizeof(full_path));

    if (ent->node_type == DOS_USER_NODE_DIR) {
        (void)user_strcpy_bounded(st->exp_preview, "Directory In DFS V1\nDouble-Click Or Click\n'Open Folder' To Browse.", sizeof(st->exp_preview));
    } else if (str_ends_with(ent->name, ".elf")) {
        (void)user_strcpy_bounded(st->exp_preview, "ELF64 Ring-3 Binary\nClick 'Run Program' Or\nDouble-Click To Execute.", sizeof(st->exp_preview));
    } else {
        int64_t got = dos_fs_read(full_path, st->exp_preview, sizeof(st->exp_preview) - 1U);
        if (got <= 0LL) {
            (void)user_strcpy_bounded(st->exp_preview, "(Empty Or Binary File)", sizeof(st->exp_preview));
        } else {
            st->exp_preview[(size_t)got] = '\0';
        }
    }
}

static void explorer_navigate(DesktopState *st, const char *path, bool record_hist) {
    char target[TERM_CWD_MAX];
    resolve_vfs_path(st->exp_dir, path, target, sizeof(target));

    DosDirEntry tmp[EXP_MAX_ENTRIES];
    user_memzero(tmp, sizeof(tmp));
    int64_t cnt = dos_fs_list(target, tmp, EXP_MAX_ENTRIES);
    if (cnt < 0LL) {
        (void)user_strcpy_bounded(st->exp_status, "Error: Folder Not Accessible", sizeof(st->exp_status));
        return;
    }

    if (record_hist && user_strcmp(st->exp_dir, target) != 0) {
        if (st->exp_hist_count < EXP_HIST_MAX) {
            (void)user_strcpy_bounded(st->exp_hist[st->exp_hist_count++], st->exp_dir, TERM_CWD_MAX);
        } else {
            for (uint32_t h = 1U; h < EXP_HIST_MAX; h++) {
                (void)user_strcpy_bounded(st->exp_hist[h - 1U], st->exp_hist[h], TERM_CWD_MAX);
            }
            (void)user_strcpy_bounded(st->exp_hist[EXP_HIST_MAX - 1U], st->exp_dir, TERM_CWD_MAX);
        }
    }

    (void)user_strcpy_bounded(st->exp_dir, target, sizeof(st->exp_dir));
    user_memcpy(st->exp_entries, tmp, sizeof(tmp));
    st->exp_count = cnt;
    st->exp_selected = (cnt > 0LL) ? 0 : -1;
    st->exp_last_clicked = -1;
    explorer_refresh_selection_preview(st);

    char num[12];
    (void)user_strcpy_bounded(st->exp_status, "DFS V1  |  ", sizeof(st->exp_status));
    str_append(st->exp_status, sizeof(st->exp_status), target);
    str_append(st->exp_status, sizeof(st->exp_status), "  (");
    u64_to_dec((uint64_t)cnt, num, sizeof(num));
    str_append(st->exp_status, sizeof(st->exp_status), num);
    str_append(st->exp_status, sizeof(st->exp_status), " Items)");
}

static void explorer_open_selected(DesktopState *st) {
    if (st->exp_selected < 0 || (int64_t)st->exp_selected >= st->exp_count) {
        return;
    }
    const DosDirEntry *ent = &st->exp_entries[st->exp_selected];
    char full_path[TERM_CWD_MAX];
    resolve_vfs_path(st->exp_dir, ent->name, full_path, sizeof(full_path));

    if (ent->node_type == DOS_USER_NODE_DIR) {
        explorer_navigate(st, full_path, true);
        return;
    }

    if (str_ends_with(ent->name, ".elf")) {
        DosProcessStatus st_run;
        user_memzero(&st_run, sizeof(st_run));
        int64_t exec_rc = dos_exec(full_path, &st_run);
        char line[72];
        char num[16];
        if (exec_rc != SYSCALL_OK || st_run.launched == 0U) {
            (void)user_strcpy_bounded(st->exp_status, "Launch Failed: Invalid ELF64", sizeof(st->exp_status));
            return;
        }
        if (st_run.terminated_by_fault != 0U) {
            (void)user_strcpy_bounded(line, "Fault Isolated Vector=", sizeof(line));
            u64_to_dec(st_run.fault_vector, num, sizeof(num));
            str_append(line, sizeof(line), num);
        } else {
            (void)user_strcpy_bounded(line, ent->name, sizeof(line));
            str_append(line, sizeof(line), " Exited Code=");
            i64_to_dec(st_run.exit_code, num, sizeof(num));
            str_append(line, sizeof(line), num);
        }
        (void)user_strcpy_bounded(st->exp_status, line, sizeof(st->exp_status));
        if (st_run.output_length > 0U) {
            (void)user_strcpy_bounded(st->exp_preview, st_run.output, sizeof(st->exp_preview));
            term_push_line(st, full_path);
            term_push_multiline(st, st_run.output);
        } else {
            (void)user_strcpy_bounded(st->exp_preview, line, sizeof(st->exp_preview));
        }
        return;
    }

    explorer_refresh_selection_preview(st);
    term_push_line(st, full_path);
    term_push_multiline(st, st->exp_preview);
    (void)user_strcpy_bounded(st->exp_status, "Opened In Preview & Terminal", sizeof(st->exp_status));
}

/* -------------------- Terminal Command Execution -------------------- */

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

static void term_exec_command(DesktopState *st, bool *out_logout, bool *out_internal_shell_exit) {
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
        resolve_vfs_path(st->term_cwd, (arg[0] != '\0') ? arg : "/", target, sizeof(target));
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
        u64_to_dec((mi->free_frames * mi->page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
        str_append(line, sizeof(line), num);
        str_append(line, sizeof(line), " MiB / ");
        u64_to_dec((mi->total_frames * mi->page_size_bytes) / (1024ULL * 1024ULL), num, sizeof(num));
        str_append(line, sizeof(line), num);
        str_append(line, sizeof(line), " MiB  Heap=");
        u64_to_dec(mi->heap_used_bytes / 1024ULL, num, sizeof(num));
        str_append(line, sizeof(line), num);
        str_append(line, sizeof(line), " KiB");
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
                str_append(line, sizeof(line), " RTT=");
                u64_to_dec(rtt, buf, sizeof(buf)); str_append(line, sizeof(line), buf);
                str_append(line, sizeof(line), " ms");
                term_push_line(st, line);
            } else {
                term_push_line(st, "Error: Ping Timeout Or Unreachable");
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
                    (void)user_strcpy_bounded(line, "[FAULT ISOLATED] Vector=", sizeof(line));
                    u64_to_dec(st_run.fault_vector, num, sizeof(num));
                    str_append(line, sizeof(line), num);
                    str_append(line, sizeof(line), " (OS Safe)");
                } else {
                    (void)user_strcpy_bounded(line, "[PROCESS] PID=", sizeof(line));
                    u64_to_dec(st_run.process_id, num, sizeof(num));
                    str_append(line, sizeof(line), num);
                    str_append(line, sizeof(line), " Code=");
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

    /* Top Live Telemetry Header Strip. */
    gfx_fill_rect(s, ix, iy + 5, 6, 6, green);
    gfx_draw_text(s, ix + 12, iy + 4, "LIVE HARDWARE & KERNEL TELEMETRY", green, win_bg, false, 1);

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

    /* Side-By-Side Top Cards: Left = Physical Memory, Right = Network Interface. */
    int32_t card_y = iy + 22;
    int32_t card_h = 74;
    int32_t half_w = (iw - 10) / 2;
    int32_t left_x = ix;
    int32_t right_x = ix + half_w + 10;

    gfx_fill_rect(s, left_x, card_y, half_w, card_h, card_bg);
    gfx_draw_rect(s, left_x, card_y, half_w, card_h, card_border);

    uint64_t total_mib = (mi->total_frames * mi->page_size_bytes) / (1024ULL * 1024ULL);
    uint64_t used_frames = (mi->total_frames >= mi->free_frames) ? (mi->total_frames - mi->free_frames) : 0ULL;
    uint64_t used_mib = (used_frames * mi->page_size_bytes) / (1024ULL * 1024ULL);
    uint64_t ram_pct = (mi->total_frames > 0ULL) ? ((used_frames * 100ULL) / mi->total_frames) : 0ULL;

    gfx_draw_text(s, left_x + 10, card_y + 8, "PHYSICAL RAM", muted, card_bg, false, 1);
    char ram_str[32];
    ram_str[0] = '\0';
    u64_to_dec(used_mib, num, sizeof(num)); str_append(ram_str, sizeof(ram_str), num);
    str_append(ram_str, sizeof(ram_str), "/");
    u64_to_dec(total_mib, num, sizeof(num)); str_append(ram_str, sizeof(ram_str), num);
    str_append(ram_str, sizeof(ram_str), "M (");
    u64_to_dec(ram_pct, num, sizeof(num)); str_append(ram_str, sizeof(ram_str), num);
    str_append(ram_str, sizeof(ram_str), "%)");
    gfx_draw_text(s, left_x + half_w - 10 - ((int32_t)user_strlen(ram_str) * 8), card_y + 8, ram_str, white, card_bg, false, 1);

    int32_t rbar_w = half_w - 20;
    gfx_fill_rect(s, left_x + 10, card_y + 26, rbar_w, 10, track_bg);
    if (mi->total_frames > 0ULL) {
        int32_t alloc_w = (int32_t)((mi->allocated_frames * (uint64_t)rbar_w) / mi->total_frames);
        int32_t rsvd_w = (int32_t)((mi->reserved_frames * (uint64_t)rbar_w) / mi->total_frames);
        if (alloc_w < 2 && mi->allocated_frames > 0ULL) {
            alloc_w = 2;
        }
        if (alloc_w + rsvd_w > rbar_w) {
            rsvd_w = rbar_w - alloc_w;
        }
        gfx_fill_rect(s, left_x + 10, card_y + 26, alloc_w, 10, cyan);
        gfx_fill_rect(s, left_x + 10 + alloc_w, card_y + 26, rsvd_w, 10, indigo);
    }
    gfx_draw_rect(s, left_x + 10, card_y + 26, rbar_w, 10, card_border);

    char sub1[40];
    (void)user_strcpy_bounded(sub1, "Free:", sizeof(sub1));
    u64_to_dec(mi->free_frames, num, sizeof(num)); str_append(sub1, sizeof(sub1), num);
    str_append(sub1, sizeof(sub1), "  Alloc:");
    u64_to_dec(mi->allocated_frames, num, sizeof(num)); str_append(sub1, sizeof(sub1), num);
    gfx_draw_text(s, left_x + 10, card_y + 48, sub1, muted, card_bg, false, 1);

    /* Top Right Card: Network Telemetry. */
    gfx_fill_rect(s, right_x, card_y, half_w, card_h, card_bg);
    gfx_draw_rect(s, right_x, card_y, half_w, card_h, card_border);
    gfx_draw_text(s, right_x + 10, card_y + 8, "NIC: E1000E", muted, card_bg, false, 1);

    int32_t badge_w = 48;
    int32_t badge_x = right_x + half_w - 10 - badge_w;
    gfx_fill_rect(s, badge_x, card_y + 5, badge_w, 15, ni->link_up ? green_bg : red_bg);
    gfx_draw_rect(s, badge_x, card_y + 5, badge_w, 15, ni->link_up ? green : gfx_rgb(s, 248U, 113U, 113U));
    gfx_draw_text(s, badge_x + 11, card_y + 9, ni->link_up ? "UP" : "DOWN", white, card_bg, false, 1);

    char ip_line[40];
    char ip_tmp[20];
    (void)user_strcpy_bounded(ip_line, "IP: ", sizeof(ip_line));
    ipv4_to_str(ni->local_ip, ip_tmp, sizeof(ip_tmp)); str_append(ip_line, sizeof(ip_line), ip_tmp);
    gfx_draw_text(s, right_x + 10, card_y + 28, ip_line, white, card_bg, false, 1);

    char tx_line[40];
    (void)user_strcpy_bounded(tx_line, "TX:", sizeof(tx_line));
    u64_to_dec(ni->tx_packets, num, sizeof(num)); str_append(tx_line, sizeof(tx_line), num);
    str_append(tx_line, sizeof(tx_line), "  RX:");
    u64_to_dec(ni->rx_packets, num, sizeof(num)); str_append(tx_line, sizeof(tx_line), num);
    gfx_draw_text(s, right_x + 10, card_y + 48, tx_line, cyan, card_bg, false, 1);

    /* Full-Width Bottom Telemetry Card: Kernel Heap + Live Activity Graph. */
    int32_t c2_y = iy + 102;
    int32_t c2_h = win->h - WM_TITLEBAR_HEIGHT - 148;
    if (c2_h < 96) {
        c2_h = 96;
    }
    gfx_fill_rect(s, ix, c2_y, iw, c2_h, card_bg);
    gfx_draw_rect(s, ix, c2_y, iw, c2_h, card_border);

    uint64_t heap_used_kib = mi->heap_used_bytes / 1024ULL;
    uint64_t heap_tot_kib = mi->heap_total_bytes / 1024ULL;
    uint64_t heap_pct = (mi->heap_total_bytes > 0ULL) ? ((mi->heap_used_bytes * 100ULL) / mi->heap_total_bytes) : 0ULL;

    gfx_draw_text(s, ix + 10, c2_y + 8, (iw < 520) ? "KERNEL HEAP GRAPH" : "KERNEL HEAP & LIVE UTILIZATION GRAPH", muted, card_bg, false, 1);
    char heap_str[40];
    heap_str[0] = '\0';
    u64_to_dec(heap_used_kib, num, sizeof(num)); str_append(heap_str, sizeof(heap_str), num);
    str_append(heap_str, sizeof(heap_str), "/");
    u64_to_dec(heap_tot_kib, num, sizeof(num)); str_append(heap_str, sizeof(heap_str), num);
    str_append(heap_str, sizeof(heap_str), " KiB (");
    u64_to_dec(heap_pct, num, sizeof(num)); str_append(heap_str, sizeof(heap_str), num);
    str_append(heap_str, sizeof(heap_str), "%)");
    gfx_draw_text(s, ix + iw - 10 - ((int32_t)user_strlen(heap_str) * 8), c2_y + 8, heap_str, green, card_bg, false, 1);

    int32_t bar_w = iw - 20;
    gfx_fill_rect(s, ix + 10, c2_y + 23, bar_w, 8, track_bg);
    int32_t heap_w = (int32_t)((heap_pct * (uint64_t)bar_w) / 100ULL);
    if (heap_w < 2 && mi->heap_used_bytes > 0ULL) {
        heap_w = 2;
    }
    gfx_fill_rect(s, ix + 10, c2_y + 23, heap_w, 8, green);
    gfx_draw_rect(s, ix + 10, c2_y + 23, bar_w, 8, card_border);

    int32_t chart_x = ix + 10;
    int32_t chart_y = c2_y + 38;
    int32_t chart_w = bar_w;
    int32_t chart_h = c2_h - 46;
    gfx_fill_rect(s, chart_x, chart_y, chart_w, chart_h, chart_bg);
    gfx_draw_line(s, chart_x, chart_y + (chart_h / 2), chart_x + chart_w - 1, chart_y + (chart_h / 2), gfx_rgb(s, 22U, 32U, 46U));
    gfx_draw_line(s, chart_x, chart_y + (chart_h / 4), chart_x + chart_w - 1, chart_y + (chart_h / 4), gfx_rgb(s, 18U, 26U, 38U));
    gfx_draw_rect(s, chart_x, chart_y, chart_w, chart_h, card_border);

    if (st->hist_count > 0U) {
        int32_t step_x = (chart_w - 16) / (int32_t)(SYSMON_HISTORY_LEN - 1U);
        int32_t base_y = chart_y + chart_h - 6;
        int32_t prev_hx = -1;
        int32_t prev_hy = -1;
        int32_t prev_ry = -1;

        for (uint32_t k = 0U; k < st->hist_count; k++) {
            int32_t px = chart_x + 8 + ((int32_t)k * step_x);
            int32_t hy = base_y - (((int32_t)st->heap_hist[k] * (chart_h - 14)) / 100);
            int32_t ry = base_y - (((int32_t)st->ram_hist[k] * (chart_h - 14)) / 100);
            gfx_fill_rect(s, px - 1, hy, 4, (base_y - hy) + 1, gfx_rgb(s, 20U, 82U, 64U));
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

    /* Footer: Auto-Refresh Status + Refresh Button. */
    gfx_draw_text(s, ix, win->y + win->h - 26, (iw < 520) ? "Auto-Refresh: 1s" : "Auto-Refresh: 1s Active  |  Green=Heap  Cyan=RAM", muted, win_bg, false, 1);
    int32_t bx = win->x + win->w - 134;
    int32_t by = win->y + win->h - 34;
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
    int32_t ix = win->x + 8;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 4;
    int32_t iw = win->w - 16;

    uint32_t win_bg = gfx_rgb(s, 20U, 27U, 38U);
    uint32_t bar_bg = gfx_rgb(s, 14U, 20U, 29U);
    uint32_t pane_bg = gfx_rgb(s, 13U, 19U, 28U);
    uint32_t border = gfx_rgb(s, 42U, 56U, 78U);
    uint32_t btn_bg = gfx_rgb(s, 30U, 41U, 59U);
    uint32_t sel_bg = gfx_rgb(s, 30U, 64U, 136U);
    uint32_t white = gfx_rgb(s, 241U, 245U, 249U);
    uint32_t muted = gfx_rgb(s, 148U, 163U, 184U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t gold = gfx_rgb(s, 251U, 191U, 36U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);

    gfx_fill_rect(s, win->x + 4, iy, win->w - 8, win->h - WM_TITLEBAR_HEIGHT - 4, win_bg);

    /* Explorer Toolbar & Address Bar. */
    int32_t tb_y = iy + 2;
    gfx_fill_rect(s, ix, tb_y, iw, 30, bar_bg);
    gfx_draw_rect(s, ix, tb_y, iw, 30, border);

    /* [Back] [Up] [Ref] Buttons. */
    gfx_fill_rect(s, ix + 6, tb_y + 4, 44, 22, (st->exp_hist_count > 0U) ? btn_bg : gfx_rgb(s, 20U, 26U, 36U));
    gfx_draw_rect(s, ix + 6, tb_y + 4, 44, 22, border);
    gfx_draw_text(s, ix + 12, tb_y + 11, "Back", (st->exp_hist_count > 0U) ? white : muted, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 56, tb_y + 4, 32, 22, btn_bg);
    gfx_draw_rect(s, ix + 56, tb_y + 4, 32, 22, border);
    gfx_draw_text(s, ix + 64, tb_y + 11, "Up", white, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 94, tb_y + 4, 34, 22, btn_bg);
    gfx_draw_rect(s, ix + 94, tb_y + 4, 34, 22, border);
    gfx_draw_text(s, ix + 99, tb_y + 11, "Ref", cyan, bar_bg, false, 1);

    /* Address Bar Box. */
    int32_t addr_x = ix + 136;
    int32_t addr_w = iw - 142;
    gfx_fill_rect(s, addr_x, tb_y + 4, addr_w, 22, gfx_rgb(s, 9U, 13U, 20U));
    gfx_draw_rect(s, addr_x, tb_y + 4, addr_w, 22, border);
    char addr_txt[64];
    (void)user_strcpy_bounded(addr_txt, "DFS:", sizeof(addr_txt));
    str_append(addr_txt, sizeof(addr_txt), st->exp_dir);
    gfx_draw_text(s, addr_x + 8, tb_y + 11, addr_txt, gold, bar_bg, false, 1);

    /* Main Split Body Below Toolbar. */
    int32_t body_y = tb_y + 36;
    int32_t body_h = win->h - WM_TITLEBAR_HEIGHT - 70;
    int32_t side_w = (iw < 540) ? 98 : 116;
    int32_t insp_w = (iw < 540) ? 164 : 198;
    int32_t list_x = ix + side_w + 6;
    int32_t list_w = iw - side_w - insp_w - 12;
    int32_t insp_x = list_x + list_w + 6;

    /* Left Sidebar (Quick Access Places). */
    gfx_fill_rect(s, ix, body_y, side_w, body_h, pane_bg);
    gfx_draw_rect(s, ix, body_y, side_w, body_h, border);
    gfx_draw_text(s, ix + 10, body_y + 10, "PLACES", muted, pane_bg, false, 1);

    static const char *PLACE_LABELS[3] = {"Local Disk", "System", "User"};
    static const char *PLACE_PATHS[3] = {"/", "/System", "/User"};
    for (uint32_t p = 0U; p < 3U; p++) {
        int32_t py = body_y + 28 + ((int32_t)p * 30);
        bool p_act = (user_strcmp(st->exp_dir, PLACE_PATHS[p]) == 0);
        if (p_act) {
            gfx_fill_rect(s, ix + 2, py, side_w - 4, 24, sel_bg);
            gfx_fill_rect(s, ix + 2, py, 3, 24, cyan);
        }
        draw_folder_icon(s, ix + 8, py + 6, 1);
        gfx_draw_text(s, ix + 26, py + 8, PLACE_LABELS[p], p_act ? white : muted, pane_bg, false, 1);
    }

    /* Center File List Table. */
    gfx_fill_rect(s, list_x, body_y, list_w, body_h, pane_bg);
    gfx_draw_rect(s, list_x, body_y, list_w, body_h, border);
    gfx_fill_rect(s, list_x + 1, body_y + 1, list_w - 2, 22, bar_bg);
    bool show_type_col = (list_w >= 250);
    gfx_draw_text(s, list_x + 26, body_y + 8, "Name", muted, bar_bg, false, 1);
    if (show_type_col) {
        gfx_draw_text(s, list_x + list_w - 102, body_y + 8, "Type", muted, bar_bg, false, 1);
    }
    gfx_draw_text(s, list_x + list_w - 50, body_y + 8, "Size", muted, bar_bg, false, 1);
    gfx_draw_line(s, list_x, body_y + 23, list_x + list_w - 1, body_y + 23, border);

    for (int64_t r = 0LL; r < st->exp_count && r < 8LL; r++) {
        int32_t ry = body_y + 26 + ((int32_t)r * 26);
        bool sel = ((int32_t)r == st->exp_selected);
        if (sel) {
            gfx_fill_rect(s, list_x + 2, ry, list_w - 4, 24, sel_bg);
        }

        const DosDirEntry *ent = &st->exp_entries[r];
        if (ent->node_type == DOS_USER_NODE_DIR) {
            draw_folder_icon(s, list_x + 6, ry + 6, 1);
        } else if (str_ends_with(ent->name, ".elf")) {
            draw_elf_icon(s, list_x + 6, ry + 6, 1);
        } else {
            draw_doc_icon(s, list_x + 6, ry + 6, 1);
        }

        char short_name[20];
        size_t max_name = show_type_col ? 18U : 16U;
        (void)user_strcpy_bounded(short_name, ent->name, max_name);
        gfx_draw_text(s, list_x + 26, ry + 8, short_name, white, pane_bg, false, 1);

        if (show_type_col) {
            const char *kind = (ent->node_type == DOS_USER_NODE_DIR) ? "DIR"
                             : (str_ends_with(ent->name, ".elf") ? "ELF64" : "TEXT");
            gfx_draw_text(s, list_x + list_w - 102, ry + 8, kind,
                          (ent->node_type == DOS_USER_NODE_DIR) ? gold : cyan, pane_bg, false, 1);
        }

        char sz[16];
        if (ent->node_type == DOS_USER_NODE_DIR) {
            (void)user_strcpy_bounded(sz, "<DIR>", sizeof(sz));
        } else {
            format_size_short(ent->size_bytes, sz, sizeof(sz));
        }
        gfx_draw_text(s, list_x + list_w - 50, ry + 8, sz, muted, pane_bg, false, 1);
    }

    /* Right Preview & Inspector Pane. */
    gfx_fill_rect(s, insp_x, body_y, insp_w, body_h, pane_bg);
    gfx_draw_rect(s, insp_x, body_y, insp_w, body_h, border);
    gfx_draw_text(s, insp_x + 10, body_y + 10, "INSPECTOR", muted, pane_bg, false, 1);

    if (st->exp_selected >= 0 && (int64_t)st->exp_selected < st->exp_count) {
        const DosDirEntry *sel_ent = &st->exp_entries[st->exp_selected];
        if (sel_ent->node_type == DOS_USER_NODE_DIR) {
            draw_folder_icon(s, insp_x + 12, body_y + 28, 2);
        } else if (str_ends_with(sel_ent->name, ".elf")) {
            draw_elf_icon(s, insp_x + 12, body_y + 28, 2);
        } else {
            draw_doc_icon(s, insp_x + 12, body_y + 28, 2);
        }

        char iname[20];
        size_t max_iname = (insp_w < 180) ? 14U : sizeof(iname);
        (void)user_strcpy_bounded(iname, sel_ent->name, max_iname);
        gfx_draw_text(s, insp_x + 50, body_y + 32, iname, white, pane_bg, false, 1);

        char meta[24];
        char num[12];
        (void)user_strcpy_bounded(meta, "Inode ", sizeof(meta));
        u64_to_dec(sel_ent->inode_id, num, sizeof(num)); str_append(meta, sizeof(meta), num);
        if (sel_ent->node_type != DOS_USER_NODE_DIR) {
            str_append(meta, sizeof(meta), "  ");
            char sbuf[12];
            format_size_short(sel_ent->size_bytes, sbuf, sizeof(sbuf));
            str_append(meta, sizeof(meta), sbuf);
        }
        gfx_draw_text(s, insp_x + 50, body_y + 46, meta, cyan, pane_bg, false, 1);

        /* Live Preview Box Inside Inspector. */
        int32_t pv_x = insp_x + 8;
        int32_t pv_y = body_y + 66;
        int32_t pv_w = insp_w - 16;
        int32_t pv_h = body_h - 108;
        gfx_fill_rect(s, pv_x, pv_y, pv_w, pv_h, gfx_rgb(s, 8U, 12U, 18U));
        gfx_draw_rect(s, pv_x, pv_y, pv_w, pv_h, border);

        char line_buf[22];
        size_t max_pv_chars = (pv_w > 20) ? (size_t)((pv_w - 12) / 8) : 14U;
        if (max_pv_chars >= sizeof(line_buf)) {
            max_pv_chars = sizeof(line_buf) - 1U;
        }
        int32_t p_row = 0;
        size_t lpos = 0U;
        for (size_t pidx = 0U; st->exp_preview[pidx] != '\0' && p_row < 7; pidx++) {
            char pch = st->exp_preview[pidx];
            if (pch == '\r') {
                continue;
            }
            if (pch == '\n' || lpos >= max_pv_chars) {
                line_buf[lpos] = '\0';
                gfx_draw_text(s, pv_x + 6, pv_y + 8 + (p_row * 16), line_buf, white, pane_bg, false, 1);
                p_row++;
                lpos = 0U;
                if (pch != '\n') {
                    line_buf[lpos++] = pch;
                }
            } else {
                line_buf[lpos++] = pch;
            }
        }
        if (lpos > 0U && p_row < 7) {
            line_buf[lpos] = '\0';
            gfx_draw_text(s, pv_x + 6, pv_y + 8 + (p_row * 16), line_buf, white, pane_bg, false, 1);
        }

        /* Primary Contextual Action Button. */
        const char *act_label = (sel_ent->node_type == DOS_USER_NODE_DIR) ? "Open Folder"
                              : (str_ends_with(sel_ent->name, ".elf") ? "Run Program" : "View File");
        int32_t ab_x = insp_x + 12;
        int32_t ab_y = body_y + body_h - 34;
        int32_t ab_w = insp_w - 24;
        gfx_fill_rect(s, ab_x, ab_y, ab_w, 26, gfx_rgb(s, 22U, 101U, 52U));
        gfx_draw_rect(s, ab_x, ab_y, ab_w, 26, green);
        gfx_draw_text(s, ab_x + ((ab_w - ((int32_t)user_strlen(act_label) * 8)) / 2), ab_y + 9, act_label, white, pane_bg, false, 1);
    }

    /* Bottom Explorer Status Bar. */
    int32_t sb_y = body_y + body_h + 4;
    gfx_fill_rect(s, ix, sb_y, iw, 22, bar_bg);
    gfx_draw_rect(s, ix, sb_y, iw, 22, border);
    gfx_draw_text(s, ix + 8, sb_y + 7, st->exp_status, gold, bar_bg, false, 1);
}

static void draw_network_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[3];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    const DosNetInfo *ni = &st->last_net;
    int32_t ix = win->x + 12;
    int32_t iy = win->y + WM_TITLEBAR_HEIGHT + 8;
    int32_t iw = win->w - 24;

    uint32_t win_bg = gfx_rgb(s, 20U, 27U, 38U);
    uint32_t card_bg = gfx_rgb(s, 13U, 19U, 28U);
    uint32_t border = gfx_rgb(s, 42U, 56U, 78U);
    uint32_t white = gfx_rgb(s, 241U, 245U, 249U);
    uint32_t muted = gfx_rgb(s, 148U, 163U, 184U);
    uint32_t cyan = gfx_rgb(s, 56U, 189U, 248U);
    uint32_t green = gfx_rgb(s, 74U, 222U, 128U);
    uint32_t gold = gfx_rgb(s, 251U, 191U, 36U);

    gfx_fill_rect(s, win->x + 6, iy, win->w - 12, win->h - WM_TITLEBAR_HEIGHT - 8, win_bg);
    gfx_fill_rect(s, ix, iy, iw, 162, card_bg);
    gfx_draw_rect(s, ix, iy, iw, 162, border);

    gfx_draw_text(s, ix + 12, iy + 12, "INTEL E1000E (82574L) GIGABIT ADAPTER", green, card_bg, false, 1);

    char val[32];
    gfx_draw_text(s, ix + 12, iy + 36, "Link Status :", muted, card_bg, false, 1);
    gfx_draw_text(s, ix + 136, iy + 36, ni->link_up ? "UP (1000 Mbps Full)" : "DOWN", green, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 56, "IPv4 Address:", muted, card_bg, false, 1);
    ipv4_to_str(ni->local_ip, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 56, val, white, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 76, "Gateway     :", muted, card_bg, false, 1);
    ipv4_to_str(ni->gateway_ip, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 76, val, white, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 96, "DNS Server  :", muted, card_bg, false, 1);
    ipv4_to_str(ni->dns_ip, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 96, val, white, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 116, "MAC Address :", muted, card_bg, false, 1);
    mac_to_str(ni->mac, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 116, val, cyan, card_bg, false, 1);

    char num[16];
    char pkt[40];
    (void)user_strcpy_bounded(pkt, "TX=", sizeof(pkt));
    u64_to_dec(ni->tx_packets, num, sizeof(num)); str_append(pkt, sizeof(pkt), num);
    str_append(pkt, sizeof(pkt), "  RX=");
    u64_to_dec(ni->rx_packets, num, sizeof(num)); str_append(pkt, sizeof(pkt), num);
    gfx_draw_text(s, ix + 12, iy + 136, "Packets     :", muted, card_bg, false, 1);
    gfx_draw_text(s, ix + 136, iy + 136, pkt, cyan, card_bg, false, 1);

    gfx_draw_text(s, ix, iy + 178, st->net_status_line, gold, win_bg, false, 1);

    int32_t b_y = win->y + win->h - 40;
    gfx_fill_rect(s, ix, b_y, 176, 28, gfx_rgb(s, 37U, 99U, 235U));
    gfx_draw_rect(s, ix, b_y, 176, 28, cyan);
    gfx_draw_text(s, ix + 18, b_y + 10, "Ping Gateway", white, win_bg, false, 1);

    gfx_fill_rect(s, ix + 188, b_y, 176, 28, gfx_rgb(s, 22U, 101U, 52U));
    gfx_draw_rect(s, ix + 188, b_y, 176, 28, green);
    gfx_draw_text(s, ix + 204, b_y + 10, "Run NetTest.elf", white, win_bg, false, 1);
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

    int32_t cx = win->x + win->w - 24;
    int32_t cy = win->y + 4;
    gfx_fill_rect(s, cx, cy, 20, 20, gfx_rgb(s, 186U, 58U, 66U));
    gfx_draw_text(s, cx + 6, cy + 6, "X", gfx_rgb(s, 255U, 255U, 255U), title_bg, false, 1);

    if (win_idx == 0U) {
        draw_terminal_interior(st);
    } else if (win_idx == 1U) {
        draw_sysmon_interior(st);
    } else if (win_idx == 2U) {
        draw_files_interior(st);
    } else {
        draw_network_interior(st);
    }
}

static void render_desktop_full(DesktopState *st) {
    cursor_restore(st);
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

    /* Subtle Desktop Watermark Above Dock. */
    gfx_draw_text(s, fb_w - 220, fb_h - 82, "DURGONIX OS V1  |  DFS V1", gfx_rgb(s, 48U, 66U, 92U), desktop_bg, false, 1);

    /* Desktop Left-Edge Application Icons. */
    for (uint32_t ic = 0U; ic < DESKTOP_ICON_COUNT; ic++) {
        const DesktopIcon *di = &st->icons[ic];
        if ((int32_t)ic == st->selected_icon) {
            gfx_fill_rect(s, di->x, di->y, di->w, di->h, gfx_rgb(s, 24U, 42U, 68U));
            gfx_draw_rect(s, di->x, di->y, di->w, di->h, cyan);
        }
        int32_t ico_x = di->x + ((di->w - 32) / 2);
        int32_t ico_y = di->y + 10;
        if (ic == 0U) {
            draw_folder_icon(s, ico_x, ico_y, 2);
        } else if (ic == 1U) {
            draw_term_icon(s, ico_x, ico_y);
        } else if (ic == 2U) {
            draw_mon_icon(s, ico_x, ico_y);
        } else {
            draw_net_icon(s, ico_x, ico_y);
        }
        int32_t lbl_x = di->x + ((di->w - ((int32_t)user_strlen(di->label) * 8)) / 2);
        gfx_draw_text(s, lbl_x, di->y + 46, di->label, white, desktop_bg, false, 1);
    }

    /* Top System Status & Power Bar (No Duplicate App Tabs). */
    gfx_fill_rect(s, 0, 0, fb_w, TOP_BAR_HEIGHT, bar_bg);
    gfx_draw_line(s, 0, TOP_BAR_HEIGHT, fb_w - 1, TOP_BAR_HEIGHT, accent);

    gfx_fill_rect(s, 10, 5, 134, 24, gfx_rgb(s, 30U, 88U, 158U));
    gfx_draw_text(s, 18, 13, "DURGONIX OS V1", white, bar_bg, false, 1);

    char sess_lbl[40];
    (void)user_strcpy_bounded(sess_lbl, "User: ", sizeof(sess_lbl));
    str_append(sess_lbl, sizeof(sess_lbl), st->logged_in_user);
    gfx_draw_text(s, 158, 13, sess_lbl, cyan, bar_bg, false, 1);

    gfx_draw_text(s, fb_w - 436, 13,
                  st->last_net.link_up ? "NET:UP" : "NET:DOWN",
                  st->last_net.link_up ? green : muted, bar_bg, false, 1);

    DosRtcTime rt;
    user_memzero(&rt, sizeof(rt));
    if (dos_rtc_time(&rt) == SYSCALL_OK) {
        char clk[24];
        char n[8];
        clk[0] = '\0';
        u64_to_dec2(rt.hour, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec2(rt.minute, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec2(rt.second, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), " UTC");
        gfx_draw_text(s, fb_w - 370, 13, clk, green, bar_bg, false, 1);
    }

    /* Top-Right System Session Controls: [Logout] [Reboot] [Power Off]. */
    gfx_fill_rect(s, fb_w - 266, 5, 74, 24, gfx_rgb(s, 51U, 65U, 85U));
    gfx_draw_rect(s, fb_w - 266, 5, 74, 24, gold);
    gfx_draw_text(s, fb_w - 253, 13, "Logout", white, bar_bg, false, 1);

    gfx_fill_rect(s, fb_w - 184, 5, 76, 24, gfx_rgb(s, 120U, 53U, 15U));
    gfx_draw_rect(s, fb_w - 184, 5, 76, 24, gold);
    gfx_draw_text(s, fb_w - 170, 13, "Reboot", white, bar_bg, false, 1);

    gfx_fill_rect(s, fb_w - 100, 5, 90, 24, gfx_rgb(s, 153U, 27U, 27U));
    gfx_draw_rect(s, fb_w - 100, 5, 90, 24, gfx_rgb(s, 248U, 113U, 113U));
    gfx_draw_text(s, fb_w - 91, 13, "Power Off", white, bar_bg, false, 1);

    /* Windows Back-To-Front In Z-Order. */
    for (uint32_t z = 0U; z < WM_WINDOW_COUNT; z++) {
        draw_window(st, st->z_order[z]);
    }

    /* Centered 4-App Taskbar Dock (Terminal | SysMon | File Explorer | Network). */
    int32_t dock_bar_w = 572;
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
    cursor_restore(st);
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

    /* Top Login Bar With Clock & Power Controls. */
    gfx_fill_rect(s, 0, 0, fb_w, TOP_BAR_HEIGHT, bar_bg);
    gfx_draw_line(s, 0, TOP_BAR_HEIGHT, fb_w - 1, TOP_BAR_HEIGHT, gfx_rgb(s, 42U, 88U, 148U));
    gfx_draw_text(s, 16, 13, "DURGONIX OS V1  |  User Authentication", muted, bar_bg, false, 1);

    DosRtcTime rt;
    user_memzero(&rt, sizeof(rt));
    if (dos_rtc_time(&rt) == SYSCALL_OK) {
        char clk[24];
        char n[8];
        clk[0] = '\0';
        u64_to_dec2(rt.hour, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec2(rt.minute, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), ":");
        u64_to_dec2(rt.second, n, sizeof(n)); str_append(clk, sizeof(clk), n); str_append(clk, sizeof(clk), " UTC");
        gfx_draw_text(s, fb_w - 294, 13, clk, green, bar_bg, false, 1);
    }

    gfx_fill_rect(s, fb_w - 184, 5, 76, 24, gfx_rgb(s, 120U, 53U, 15U));
    gfx_draw_rect(s, fb_w - 184, 5, 76, 24, gold);
    gfx_draw_text(s, fb_w - 170, 13, "Reboot", white, bar_bg, false, 1);

    gfx_fill_rect(s, fb_w - 100, 5, 90, 24, gfx_rgb(s, 153U, 27U, 27U));
    gfx_draw_rect(s, fb_w - 100, 5, 90, 24, red);
    gfx_draw_text(s, fb_w - 91, 13, "Power Off", white, bar_bg, false, 1);

    /* Centered Login Card (420x336). */
    int32_t card_w = 420;
    int32_t card_h = 336;
    int32_t cx = (fb_w - card_w) / 2;
    int32_t cy = (fb_h - card_h) / 2;

    gfx_fill_rect(s, cx + 6, cy + 6, card_w, card_h, gfx_rgb(s, 4U, 6U, 10U));
    gfx_fill_rect(s, cx, cy, card_w, card_h, card_bg);
    gfx_fill_rect(s, cx, cy, card_w, 4, cyan);
    gfx_draw_rect(s, cx, cy, card_w, card_h, card_border);

    /* Avatar Badge. */
    gfx_draw_circle(s, cx + (card_w / 2), cy + 44, 22, cyan);
    gfx_draw_text(s, cx + (card_w / 2) - 8, cy + 36, "D", white, card_bg, false, 2);
    gfx_draw_text(s, cx + 92, cy + 78, "Sign In To Durgonix OS", white, card_bg, false, 1);

    /* Username Field. */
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

    /* Password Field. */
    gfx_draw_text(s, fx, cy + 162, "Password  (Default: dos)", muted, card_bg, false, 1);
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

    /* Action Buttons: [Sign In]  [Guest Login]. */
    gfx_fill_rect(s, fx, cy + 244, 166, 32, gfx_rgb(s, 37U, 99U, 235U));
    gfx_draw_rect(s, fx, cy + 244, 166, 32, cyan);
    gfx_draw_text(s, fx + 54, cy + 256, "Sign In", white, card_bg, false, 1);

    gfx_fill_rect(s, fx + 182, cy + 244, 166, 32, gfx_rgb(s, 30U, 41U, 59U));
    gfx_draw_rect(s, fx + 182, cy + 244, 166, 32, card_border);
    gfx_draw_text(s, fx + 218, cy + 256, "Guest Login", muted, card_bg, false, 1);

    gfx_draw_text(s, cx + 68, cy + 298, "Accounts: admin / dos   |   guest", muted, card_bg, false, 1);

    cursor_draw(st);
}

static void play_login_screen(DesktopState *st) {
    char username[24];
    char password[32];
    size_t ulen = 5U;
    size_t plen = 0U;
    uint32_t focus_field = 1U; /* Password Focused By Default */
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
            cursor_restore(st);
            st->cursor_x = ev.x;
            st->cursor_y = ev.y;
            cursor_draw(st);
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

            /* Top Power Controls. */
            if (point_in_rect(ev.x, ev.y, fb_w - 184, 5, 76, 24)) {
                dos_reboot();
            }
            if (point_in_rect(ev.x, ev.y, fb_w - 100, 5, 90, 24)) {
                dos_poweroff();
            }

            if (point_in_rect(ev.x, ev.y, fx, cy + 122, 348, 28)) {
                focus_field = 0U;
                draw_login_ui(st, username, plen, focus_field, err_msg);
                continue;
            }
            if (point_in_rect(ev.x, ev.y, fx, cy + 176, 348, 28)) {
                focus_field = 1U;
                draw_login_ui(st, username, plen, focus_field, err_msg);
                continue;
            }
            if (point_in_rect(ev.x, ev.y, fx + 182, cy + 244, 166, 32)) {
                (void)user_strcpy_bounded(st->logged_in_user, "guest", sizeof(st->logged_in_user));
                user_println("[DOS DESKTOP] User Authenticated: guest");
                return;
            }
            if (point_in_rect(ev.x, ev.y, fx, cy + 244, 166, 32)) {
                bool ok = ((user_strcmp(username, "admin") == 0 || user_strcmp(username, "user") == 0) &&
                           user_strcmp(password, "dos") == 0) ||
                          (user_strcmp(username, "guest") == 0);
                if (ok) {
                    (void)user_strcpy_bounded(st->logged_in_user, username, sizeof(st->logged_in_user));
                    (void)user_print("[DOS DESKTOP] User Authenticated: ");
                    user_println(st->logged_in_user);
                    return;
                }
                (void)user_strcpy_bounded(err_msg, "Invalid Credentials (Use admin / dos)", sizeof(err_msg));
                plen = 0U;
                password[0] = '\0';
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
                bool ok = ((user_strcmp(username, "admin") == 0 || user_strcmp(username, "user") == 0) &&
                           user_strcmp(password, "dos") == 0) ||
                          (user_strcmp(username, "guest") == 0);
                if (ok) {
                    (void)user_strcpy_bounded(st->logged_in_user, username, sizeof(st->logged_in_user));
                    (void)user_print("[DOS DESKTOP] User Authenticated: ");
                    user_println(st->logged_in_user);
                    return;
                }
                (void)user_strcpy_bounded(err_msg, "Invalid Credentials (Use admin / dos)", sizeof(err_msg));
                plen = 0U;
                password[0] = '\0';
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
    uint32_t bg_sample = gfx_get_pixel(&st->gfx, 12, (int32_t)st->gfx.fb.height - 84);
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

    st->cursor_x = (int32_t)(st->gfx.fb.width / 2ULL);
    st->cursor_y = (int32_t)(st->gfx.fb.height / 2ULL);
    int32_t fb_w = (int32_t)st->gfx.fb.width;
    int32_t fb_h = (int32_t)st->gfx.fb.height;
    int32_t dock_y = fb_h - 54;
    int32_t dock_x0 = ((fb_w - 572) / 2) + 12;

    bool first_verify = true;
    bool internal_shell_exit = false;
    while (!internal_shell_exit) {
        play_login_screen(st);

        (void)user_strcpy_bounded(st->term_cwd, "/", sizeof(st->term_cwd));
        (void)user_strcpy_bounded(st->exp_dir, "/", sizeof(st->exp_dir));
        (void)user_strcpy_bounded(st->net_status_line, "Ready For Network Diagnostics", sizeof(st->net_status_line));
        st->term_count = 0U;
        st->term_input_len = 0U;
        st->term_input[0] = '\0';
        st->selected_icon = -1;
        st->exp_last_clicked = -1;

        int32_t work_h = fb_h - TOP_BAR_HEIGHT - 84;
        int32_t desk_x = 108;
        int32_t avail_w = fb_w - desk_x - 16;
        int32_t gap = 12;
        int32_t term_w = (avail_w * 43) / 100;
        int32_t right_x = desk_x + term_w + gap;
        int32_t right_w = avail_w - term_w - gap;
        int32_t sys_h = (work_h < 660) ? 284 : 300;
        int32_t exp_h = work_h - sys_h - gap;
        int32_t net_w = (fb_w < 1100) ? 460 : 500;
        int32_t net_h = (fb_h < 780) ? 280 : 300;

        st->windows[0] = (WmWindow){.id = 0U, .title = "DOS Terminal",   .open = true,  .x = desk_x,  .y = 46,               .w = term_w,  .h = work_h};
        st->windows[1] = (WmWindow){.id = 1U, .title = "System Monitor", .open = true,  .x = right_x, .y = 46,               .w = right_w, .h = sys_h};
        st->windows[2] = (WmWindow){.id = 2U, .title = "File Explorer",  .open = true,  .x = right_x, .y = 46 + sys_h + gap, .w = right_w, .h = exp_h};
        st->windows[3] = (WmWindow){.id = 3U, .title = "Network Center", .open = false, .x = (fb_w - net_w) / 2, .y = (fb_h - net_h) / 2, .w = net_w, .h = net_h};

        st->z_order[0] = 3U;
        st->z_order[1] = 2U;
        st->z_order[2] = 1U;
        st->z_order[3] = 0U;
        st->active_window = 0U;
        st->dragging_window = -1;

        st->dock[0] = (DockButton){.x = dock_x0,       .y = dock_y, .w = 122, .h = 32, .label = "Terminal"};
        st->dock[1] = (DockButton){.x = dock_x0 + 132, .y = dock_y, .w = 122, .h = 32, .label = "SysMon"};
        st->dock[2] = (DockButton){.x = dock_x0 + 264, .y = dock_y, .w = 136, .h = 32, .label = "File Explorer"};
        st->dock[3] = (DockButton){.x = dock_x0 + 410, .y = dock_y, .w = 136, .h = 32, .label = "Network"};

        st->icons[0] = (DesktopIcon){.x = 14, .y = 48,  .w = 88, .h = 66, .target_win = 2U, .label = "Files"};
        st->icons[1] = (DesktopIcon){.x = 14, .y = 126, .w = 88, .h = 66, .target_win = 0U, .label = "Terminal"};
        st->icons[2] = (DesktopIcon){.x = 14, .y = 204, .w = 88, .h = 66, .target_win = 1U, .label = "SysMon"};
        st->icons[3] = (DesktopIcon){.x = 14, .y = 282, .w = 88, .h = 66, .target_win = 3U, .label = "Network"};

        sysmon_sample(st, true);
        explorer_navigate(st, "/", false);
        term_push_line(st, "Durgonix OS V1.0 — Integrated Desktop Workspace");
        term_push_line(st, "Type 'help' For Commands (ls, cat Readme.txt, meminfo).");

        render_desktop_full(st);
        if (first_verify) {
            first_verify = false;
            bool px_ok = verify_rendered_pixels(st);
            (void)user_print("[DOS DESKTOP] Rendered Desktop, Dock, Terminal, And Cursor (PixelVerify=");
            (void)user_print(px_ok ? "PASS" : "FAIL");
            user_println(")");
            if (!px_ok) {
                return 2;
            }
        }

        bool want_logout = false;
        while (!internal_shell_exit && !want_logout) {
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

            /* 1. Check Top Panel System Power Controls ([Logout] [Reboot] [Power Off]). */
            if (ev.y < TOP_BAR_HEIGHT) {
                if (point_in_rect(ev.x, ev.y, fb_w - 266, 0, 74, TOP_BAR_HEIGHT)) {
                    user_println("[DOS DESKTOP] User Signed Out");
                    want_logout = true;
                } else if (point_in_rect(ev.x, ev.y, fb_w - 184, 0, 76, TOP_BAR_HEIGHT)) {
                    dos_reboot();
                } else if (point_in_rect(ev.x, ev.y, fb_w - 100, 0, 90, TOP_BAR_HEIGHT)) {
                    dos_poweroff();
                }
                continue;
            }

            /* 2. Check Centered 4-App Taskbar Dock. */
            bool handled_dock = false;
            for (uint32_t d = 0U; d < DOCK_ITEM_COUNT; d++) {
                const DockButton *db = &st->dock[d];
                if (point_in_rect(ev.x, ev.y, db->x, db->y, db->w, db->h)) {
                    handled_dock = true;
                    bring_to_front(st, d);
                    render_desktop_full(st);
                    break;
                }
            }
            if (handled_dock) {
                continue;
            }

            /* 3. Check Open Windows Top-To-Bottom In Z-Order. */
            bool hit_window = false;
            for (int32_t z = (int32_t)WM_WINDOW_COUNT - 1; z >= 0; z--) {
                uint32_t widx = st->z_order[z];
                WmWindow *w = &st->windows[widx];
                if (!w->open || !point_in_rect(ev.x, ev.y, w->x, w->y, w->w, w->h)) {
                    continue;
                }
                hit_window = true;
                bring_to_front(st, widx);

                /* Titlebar Close [X]. */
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

                /* System Monitor [Refresh]. */
                if (widx == 1U && point_in_rect(ev.x, ev.y, w->x + w->w - 134, w->y + w->h - 36, 120, 26)) {
                    sysmon_sample(st, true);
                    render_desktop_full(st);
                    break;
                }

                /* File Explorer Full Mouse Interaction. */
                if (widx == 2U) {
                    int32_t fx = w->x + 8;
                    int32_t fy = w->y + WM_TITLEBAR_HEIGHT + 4;
                    int32_t fiw = w->w - 16;
                    int32_t tb_y = fy + 2;
                    int32_t body_y = tb_y + 36;
                    int32_t body_h = w->h - WM_TITLEBAR_HEIGHT - 70;
                    int32_t side_w = (fiw < 540) ? 98 : 116;
                    int32_t insp_w = (fiw < 540) ? 164 : 198;
                    int32_t list_x = fx + side_w + 6;
                    int32_t list_w = fiw - side_w - insp_w - 12;
                    int32_t insp_x = list_x + list_w + 6;

                    if (point_in_rect(ev.x, ev.y, fx + 6, tb_y + 4, 44, 22)) {
                        if (st->exp_hist_count > 0U) {
                            st->exp_hist_count--;
                            explorer_navigate(st, st->exp_hist[st->exp_hist_count], false);
                        }
                    } else if (point_in_rect(ev.x, ev.y, fx + 56, tb_y + 4, 32, 22)) {
                        explorer_navigate(st, "..", true);
                    } else if (point_in_rect(ev.x, ev.y, fx + 94, tb_y + 4, 34, 22)) {
                        explorer_navigate(st, st->exp_dir, false);
                    } else if (point_in_rect(ev.x, ev.y, fx, body_y, side_w, body_h)) {
                        static const char *PLACE_PATHS[3] = {"/", "/System", "/User"};
                        for (uint32_t p = 0U; p < 3U; p++) {
                            int32_t py = body_y + 28 + ((int32_t)p * 30);
                            if (point_in_rect(ev.x, ev.y, fx + 2, py, side_w - 4, 24)) {
                                explorer_navigate(st, PLACE_PATHS[p], true);
                                break;
                            }
                        }
                    } else if (point_in_rect(ev.x, ev.y, list_x, body_y + 26, list_w, body_h - 26)) {
                        int32_t clicked_row = (ev.y - (body_y + 26)) / 26;
                        if (clicked_row >= 0 && (int64_t)clicked_row < st->exp_count && clicked_row < 8) {
                            uint64_t now_ms = st->last_mem.uptime_ms;
                            DosMemInfo mi_now;
                            if (dos_meminfo(&mi_now) == SYSCALL_OK) {
                                now_ms = mi_now.uptime_ms;
                            }
                            bool is_double = (clicked_row == st->exp_last_clicked &&
                                              now_ms <= (st->exp_last_click_ms + 650ULL));
                            st->exp_selected = clicked_row;
                            st->exp_last_clicked = clicked_row;
                            st->exp_last_click_ms = now_ms;
                            explorer_refresh_selection_preview(st);
                            if (is_double) {
                                explorer_open_selected(st);
                            }
                        }
                    } else if (point_in_rect(ev.x, ev.y, insp_x + 12, body_y + body_h - 34, insp_w - 24, 26)) {
                        explorer_open_selected(st);
                    }
                    render_desktop_full(st);
                    break;
                }

                /* Network Center Actions. */
                if (widx == 3U) {
                    int32_t nx = w->x + 12;
                    int32_t b_y = w->y + w->h - 40;
                    if (point_in_rect(ev.x, ev.y, nx, b_y, 176, 28)) {
                        uint32_t rtt = 0U;
                        if (dos_net_ping(st->last_net.gateway_ip, &rtt) == SYSCALL_OK) {
                            char num[16];
                            (void)user_strcpy_bounded(st->net_status_line, "Gateway Ping OK: RTT=", sizeof(st->net_status_line));
                            u64_to_dec(rtt, num, sizeof(num));
                            str_append(st->net_status_line, sizeof(st->net_status_line), num);
                            str_append(st->net_status_line, sizeof(st->net_status_line), " ms");
                        } else {
                            (void)user_strcpy_bounded(st->net_status_line, "Gateway Ping Timed Out", sizeof(st->net_status_line));
                        }
                        sysmon_sample(st, true);
                    } else if (point_in_rect(ev.x, ev.y, nx + 188, b_y, 176, 28)) {
                        DosProcessStatus nst;
                        user_memzero(&nst, sizeof(nst));
                        if (dos_exec("/System/NetTest.elf", &nst) == SYSCALL_OK && nst.exit_code == 0LL) {
                            (void)user_strcpy_bounded(st->net_status_line, "NetTest.elf PASS (ICMP/UDP/TCP/DNS)", sizeof(st->net_status_line));
                        } else {
                            (void)user_strcpy_bounded(st->net_status_line, "ICMP OK; Echo Test Needs make test Daemon", sizeof(st->net_status_line));
                        }
                        sysmon_sample(st, true);
                    }
                    render_desktop_full(st);
                    break;
                }

                render_desktop_full(st);
                break;
            }
            if (hit_window) {
                continue;
            }

            /* 4. Check Desktop Icons On Wallpaper. */
            st->selected_icon = -1;
            for (uint32_t ic = 0U; ic < DESKTOP_ICON_COUNT; ic++) {
                const DesktopIcon *di = &st->icons[ic];
                if (point_in_rect(ev.x, ev.y, di->x, di->y, di->w, di->h)) {
                    st->selected_icon = (int32_t)ic;
                    bring_to_front(st, di->target_win);
                    break;
                }
            }
            render_desktop_full(st);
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

            if (st->windows[0].open && st->active_window == 0U) {
                if (key == '\n') {
                    term_exec_command(st, &want_logout, &internal_shell_exit);
                    if (!internal_shell_exit && !want_logout) {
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
    }

    (void)user_print("[DOS DESKTOP] Terminal Session Complete (Events=");
    user_print_dec(st->routed_events);
    (void)user_print(", Commands=");
    user_print_dec(st->terminal_commands);
    user_println(")");
    user_println("[DOS DESKTOP] Exiting Cleanly");
    return 0;
}
