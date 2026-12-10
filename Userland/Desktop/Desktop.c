#include "DosGfx.h"
#include "DosUserRuntime.h"

#define WM_WINDOW_COUNT     3U
#define WM_TITLEBAR_HEIGHT  28
#define TOP_BAR_HEIGHT      34

typedef struct GuiButton {
    int32_t rel_x;
    int32_t rel_y;
    int32_t w;
    int32_t h;
    const char *label;
} GuiButton;

typedef struct WmWindow {
    uint32_t id;
    const char *title;
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    GuiButton primary_btn;
} WmWindow;

typedef struct DesktopState {
    DosGfxSurface gfx;
    WmWindow windows[WM_WINDOW_COUNT];
    uint32_t z_order[WM_WINDOW_COUNT];
    uint32_t active_window;
    int32_t cursor_x;
    int32_t cursor_y;
    uint64_t routed_events;
    uint32_t action_clicks;
    uint32_t monitor_refreshes;
    char last_event_label[64];
    char readme_line[64];
} DesktopState;

static void uint_to_str(uint64_t val, char *buf, size_t cap) {
    char tmp[24];
    size_t len = 0U;
    if (val == 0ULL) {
        tmp[len++] = '0';
    } else {
        while (val > 0ULL && len < sizeof(tmp)) {
            tmp[len++] = (char)('0' + (val % 10ULL));
            val /= 10ULL;
        }
    }
    size_t out = 0U;
    while (len > 0U && (out + 1U) < cap) {
        buf[out++] = tmp[--len];
    }
    buf[out] = '\0';
}

static void draw_button(DosGfxSurface *s, const WmWindow *win, const GuiButton *btn, bool win_active) {
    int32_t bx = win->x + btn->rel_x;
    int32_t by = win->y + WM_TITLEBAR_HEIGHT + btn->rel_y;
    uint32_t bg = win_active ? gfx_rgb(s, 36U, 108U, 184U) : gfx_rgb(s, 62U, 72U, 88U);
    uint32_t border = gfx_rgb(s, 140U, 190U, 240U);
    uint32_t fg = gfx_rgb(s, 245U, 248U, 252U);

    gfx_fill_rect(s, bx, by, btn->w, btn->h, bg);
    gfx_draw_rect(s, bx, by, btn->w, btn->h, border);
    gfx_draw_text(s, bx + 12, by + 10, btn->label, fg, bg, false, 1);
}

static void draw_sysmon_contents(DesktopState *st, const WmWindow *win, bool active) {
    DosGfxSurface *s = &st->gfx;
    int32_t cx = win->x + 16;
    int32_t cy = win->y + WM_TITLEBAR_HEIGHT + 16;
    uint32_t fg = gfx_rgb(s, 226U, 232U, 240U);
    uint32_t accent = gfx_rgb(s, 94U, 212U, 152U);
    uint32_t panel_bg = gfx_rgb(s, 28U, 36U, 48U);

    DosMemInfo mem;
    user_memzero(&mem, sizeof(mem));
    (void)dos_meminfo(&mem);

    DosNetInfo net;
    user_memzero(&net, sizeof(net));
    (void)dos_net_info(&net);

    char num[24];
    gfx_draw_text(s, cx, cy, "DOS V1 Kernel Telemetry", accent, panel_bg, false, 1);

    gfx_draw_text(s, cx, cy + 24, "Free Frames:", fg, panel_bg, false, 1);
    uint_to_str(mem.free_frames, num, sizeof(num));
    gfx_draw_text(s, cx + 112, cy + 24, num, accent, panel_bg, false, 1);

    gfx_draw_text(s, cx, cy + 44, "Heap Used B:", fg, panel_bg, false, 1);
    uint_to_str(mem.heap_used_bytes, num, sizeof(num));
    gfx_draw_text(s, cx + 112, cy + 44, num, accent, panel_bg, false, 1);

    gfx_draw_text(s, cx, cy + 64, "NIC Status :", fg, panel_bg, false, 1);
    gfx_draw_text(s, cx + 112, cy + 64, (net.link_up != 0U) ? "UP (10.0.2.15)" : "DOWN", accent, panel_bg, false, 1);

    gfx_draw_text(s, cx, cy + 84, "Refreshes  :", fg, panel_bg, false, 1);
    uint_to_str(st->monitor_refreshes, num, sizeof(num));
    gfx_draw_text(s, cx + 112, cy + 84, num, accent, panel_bg, false, 1);

    /* Render Basic Shapes Inside Utility Window (Bar + Circle Indicator). */
    gfx_fill_rect(s, cx, cy + 114, 240, 14, gfx_rgb(s, 45U, 55U, 72U));
    gfx_fill_rect(s, cx, cy + 114, 180, 14, accent);
    gfx_draw_circle(s, cx + 290, cy + 120, 16, accent);
    gfx_draw_line(s, cx + 278, cy + 120, cx + 302, cy + 120, fg);

    draw_button(s, win, &win->primary_btn, active);
}

static void draw_notes_contents(DesktopState *st, const WmWindow *win, bool active) {
    DosGfxSurface *s = &st->gfx;
    int32_t cx = win->x + 16;
    int32_t cy = win->y + WM_TITLEBAR_HEIGHT + 16;
    uint32_t fg = gfx_rgb(s, 232U, 238U, 246U);
    uint32_t warn = gfx_rgb(s, 250U, 204U, 96U);
    uint32_t panel_bg = gfx_rgb(s, 28U, 36U, 48U);

    gfx_draw_text(s, cx, cy, "File /Readme.txt:", warn, panel_bg, false, 1);
    gfx_draw_text(s, cx, cy + 20, st->readme_line, fg, panel_bg, false, 1);

    char num[24];
    uint_to_str(st->action_clicks, num, sizeof(num));
    gfx_draw_text(s, cx, cy + 56, "Widget Counter:", fg, panel_bg, false, 1);
    gfx_draw_text(s, cx + 132, cy + 56, num, warn, panel_bg, false, 1);

    draw_button(s, win, &win->primary_btn, active);
}

static void draw_input_contents(DesktopState *st, const WmWindow *win, bool active) {
    DosGfxSurface *s = &st->gfx;
    int32_t cx = win->x + 16;
    int32_t cy = win->y + WM_TITLEBAR_HEIGHT + 16;
    uint32_t fg = gfx_rgb(s, 226U, 232U, 240U);
    uint32_t cyan = gfx_rgb(s, 96U, 210U, 240U);
    uint32_t panel_bg = gfx_rgb(s, 28U, 36U, 48U);

    char xbuf[24], ybuf[24], evbuf[24];
    uint_to_str((uint64_t)st->cursor_x, xbuf, sizeof(xbuf));
    uint_to_str((uint64_t)st->cursor_y, ybuf, sizeof(ybuf));
    uint_to_str(st->routed_events, evbuf, sizeof(evbuf));

    gfx_draw_text(s, cx, cy, "Routed Events:", fg, panel_bg, false, 1);
    gfx_draw_text(s, cx + 124, cy, evbuf, cyan, panel_bg, false, 1);

    gfx_draw_text(s, cx, cy + 24, "Cursor X     :", fg, panel_bg, false, 1);
    gfx_draw_text(s, cx + 124, cy + 24, xbuf, cyan, panel_bg, false, 1);

    gfx_draw_text(s, cx, cy + 48, "Cursor Y     :", fg, panel_bg, false, 1);
    gfx_draw_text(s, cx + 124, cy + 48, ybuf, cyan, panel_bg, false, 1);

    gfx_draw_text(s, cx, cy + 72, "Last Event   :", fg, panel_bg, false, 1);
    gfx_draw_text(s, cx + 124, cy + 72, st->last_event_label, cyan, panel_bg, false, 1);

    draw_button(s, win, &win->primary_btn, active);
}

static void draw_window(DesktopState *st, uint32_t win_idx) {
    const WmWindow *win = &st->windows[win_idx];
    DosGfxSurface *s = &st->gfx;
    bool active = (win_idx == st->active_window);

    uint32_t bg = gfx_rgb(s, 28U, 36U, 48U);
    uint32_t title_bg = active ? gfx_rgb(s, 30U, 96U, 168U) : gfx_rgb(s, 52U, 60U, 74U);
    uint32_t border = active ? gfx_rgb(s, 110U, 185U, 255U) : gfx_rgb(s, 84U, 94U, 112U);
    uint32_t title_fg = gfx_rgb(s, 248U, 250U, 252U);

    gfx_fill_rect(s, win->x + 4, win->y + 4, win->w, win->h, gfx_rgb(s, 10U, 14U, 20U));
    gfx_fill_rect(s, win->x, win->y, win->w, win->h, bg);
    gfx_fill_rect(s, win->x, win->y, win->w, WM_TITLEBAR_HEIGHT, title_bg);
    gfx_draw_rect(s, win->x, win->y, win->w, win->h, border);
    gfx_draw_text(s, win->x + 12, win->y + 10, win->title, title_fg, title_bg, false, 1);

    if (win_idx == 0U) {
        draw_sysmon_contents(st, win, active);
    } else if (win_idx == 1U) {
        draw_notes_contents(st, win, active);
    } else {
        draw_input_contents(st, win, active);
    }
}

static void draw_cursor(DesktopState *st) {
    DosGfxSurface *s = &st->gfx;
    int32_t x = st->cursor_x;
    int32_t y = st->cursor_y;
    uint32_t white = gfx_rgb(s, 255U, 255U, 255U);
    uint32_t dark = gfx_rgb(s, 16U, 20U, 28U);

    gfx_fill_rect(s, x, y, 12, 12, dark);
    gfx_fill_rect(s, x + 1, y + 1, 9, 9, white);
    gfx_draw_line(s, x + 2, y + 2, x + 11, y + 11, white);
}

static void render_desktop(DesktopState *st) {
    DosGfxSurface *s = &st->gfx;
    uint32_t desktop_bg = gfx_rgb(s, 18U, 26U, 38U);
    uint32_t topbar_bg = gfx_rgb(s, 14U, 18U, 26U);
    uint32_t bar_fg = gfx_rgb(s, 224U, 234U, 248U);

    gfx_fill_rect(s, 0, 0, (int32_t)s->fb.width, (int32_t)s->fb.height, desktop_bg);
    gfx_fill_rect(s, 0, 0, (int32_t)s->fb.width, TOP_BAR_HEIGHT, topbar_bg);
    gfx_draw_line(s, 0, TOP_BAR_HEIGHT, (int32_t)s->fb.width - 1, TOP_BAR_HEIGHT, gfx_rgb(s, 64U, 88U, 122U));

    gfx_draw_text(s, 16, 13, "DOS V1 Desktop  |  Tab: Switch Window  |  Space: Trigger Action  |  Q: Return To Shell", bar_fg, topbar_bg, false, 1);

    for (uint32_t z = 0U; z < WM_WINDOW_COUNT; z++) {
        draw_window(st, st->z_order[z]);
    }
    draw_cursor(st);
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
}

static bool point_in_rect(int32_t px, int32_t py, int32_t rx, int32_t ry, int32_t rw, int32_t rh) {
    return (px >= rx && px < (rx + rw) && py >= ry && py < (ry + rh));
}

static void activate_window_action(DesktopState *st, uint32_t win_idx, bool *out_should_quit) {
    if (win_idx == 0U) {
        st->monitor_refreshes++;
        (void)user_strcpy_bounded(st->last_event_label, "MonitorRefreshed", sizeof(st->last_event_label));
    } else if (win_idx == 1U) {
        st->action_clicks++;
        (void)user_strcpy_bounded(st->last_event_label, "CounterButtonClicked", sizeof(st->last_event_label));
    } else if (win_idx == 2U) {
        *out_should_quit = true;
    }
}

static bool verify_rendered_pixels(const DesktopState *st) {
    const DosGfxSurface *s = &st->gfx;
    uint32_t bg_sample = gfx_get_pixel(s, 10, 600);
    uint32_t top_sample = gfx_get_pixel(s, 16, 13);
    uint32_t win_title = gfx_get_pixel(s, st->windows[0].x + 2, st->windows[0].y + 2);
    uint32_t cursor_px = gfx_get_pixel(s, st->cursor_x + 2, st->cursor_y + 2);

    if (bg_sample == top_sample && bg_sample == win_title && bg_sample == cursor_px) {
        return false;
    }
    return true;
}

int64_t user_main(void) {
    DesktopState st;
    user_memzero(&st, sizeof(st));

    if (!gfx_initialize(&st.gfx)) {
        user_println("[DOS DESKTOP] Error: Linear Framebuffer Unavailable");
        return 1;
    }

    (void)user_print("[DOS DESKTOP] Framebuffer Active ");
    user_print_dec(st.gfx.fb.width);
    user_putc('x');
    user_print_dec(st.gfx.fb.height);
    user_putc('@');
    user_print_dec(st.gfx.fb.bpp);
    (void)user_print(" MappedAt=");
    user_print_hex(st.gfx.fb.mapped_address);
    user_putc('\n');

    (void)user_strcpy_bounded(st.last_event_label, "Ready", sizeof(st.last_event_label));
    if (dos_fs_read("/Readme.txt", st.readme_line, sizeof(st.readme_line) - 1U) < 0LL) {
        (void)user_strcpy_bounded(st.readme_line, "Welcome To DOS V1 Desktop", sizeof(st.readme_line));
    }
    for (size_t i = 0U; st.readme_line[i] != '\0'; i++) {
        if (st.readme_line[i] == '\n' || st.readme_line[i] == '\r') {
            st.readme_line[i] = '\0';
            break;
        }
    }

    st.windows[0] = (WmWindow){
        .id = 0U, .title = "System Monitor Utility", .x = 40, .y = 64, .w = 420, .h = 250,
        .primary_btn = {.rel_x = 16, .rel_y = 152, .w = 170, .h = 28, .label = "Refresh Telemetry"}
    };
    st.windows[1] = (WmWindow){
        .id = 1U, .title = "Workspace & GUI Toolkit", .x = 500, .y = 90, .w = 480, .h = 220,
        .primary_btn = {.rel_x = 16, .rel_y = 120, .w = 180, .h = 28, .label = "Increment Counter"}
    };
    st.windows[2] = (WmWindow){
        .id = 2U, .title = "Input Router Inspector", .x = 220, .y = 360, .w = 460, .h = 210,
        .primary_btn = {.rel_x = 16, .rel_y = 114, .w = 170, .h = 28, .label = "Exit Desktop Shell"}
    };

    st.z_order[0] = 2U;
    st.z_order[1] = 1U;
    st.z_order[2] = 0U;
    st.active_window = 0U;
    st.cursor_x = (int32_t)(st.gfx.fb.width / 2ULL);
    st.cursor_y = (int32_t)(st.gfx.fb.height / 2ULL);

    render_desktop(&st);
    bool pixels_ok = verify_rendered_pixels(&st);
    (void)user_print("[DOS DESKTOP] Rendered Windows, Shapes, Text, And Cursor (PixelVerify=");
    (void)user_print(pixels_ok ? "PASS" : "FAIL");
    user_println(")");
    if (!pixels_ok) {
        return 2;
    }

    bool should_quit = false;
    while (!should_quit) {
        DosInputEvent ev;
        user_memzero(&ev, sizeof(ev));
        if (dos_input_poll(&ev, 50ULL) <= 0LL) {
            continue;
        }

        st.routed_events++;
        bool dirty = false;

        if (ev.type == DOS_INPUT_MOUSE_MOVE) {
            st.cursor_x = ev.x;
            st.cursor_y = ev.y;
            (void)user_strcpy_bounded(st.last_event_label, "MouseMove", sizeof(st.last_event_label));
            dirty = true;
        } else if (ev.type == DOS_INPUT_MOUSE_BUTTON) {
            st.cursor_x = ev.x;
            st.cursor_y = ev.y;
            if (ev.pressed != 0U) {
                for (int32_t z = (int32_t)WM_WINDOW_COUNT - 1; z >= 0; z--) {
                    uint32_t widx = st.z_order[z];
                    const WmWindow *w = &st.windows[widx];
                    if (point_in_rect(ev.x, ev.y, w->x, w->y, w->w, w->h)) {
                        bring_to_front(&st, widx);
                        int32_t bx = w->x + w->primary_btn.rel_x;
                        int32_t by = w->y + WM_TITLEBAR_HEIGHT + w->primary_btn.rel_y;
                        if (point_in_rect(ev.x, ev.y, bx, by, w->primary_btn.w, w->primary_btn.h)) {
                            activate_window_action(&st, widx, &should_quit);
                        }
                        break;
                    }
                }
            }
            dirty = true;
        } else if (ev.type == DOS_INPUT_KEY && ev.pressed != 0U) {
            char key = (char)ev.ascii;
            if (key == '\t') {
                uint32_t next_win = (st.active_window + 1U) % WM_WINDOW_COUNT;
                bring_to_front(&st, next_win);
                (void)user_strcpy_bounded(st.last_event_label, "FocusSwitched(Tab)", sizeof(st.last_event_label));
                dirty = true;
            } else if (key == ' ' || key == '\n') {
                activate_window_action(&st, st.active_window, &should_quit);
                dirty = true;
            } else if (key == 'q' || key == 'Q' || ev.ascii == 27U) {
                should_quit = true;
            } else if (key == 'w' || key == 'W') {
                st.cursor_y = (st.cursor_y >= 16) ? (st.cursor_y - 16) : 0;
                dirty = true;
            } else if (key == 's' || key == 'S') {
                st.cursor_y += 16;
                dirty = true;
            } else if (key == 'a' || key == 'A') {
                st.cursor_x = (st.cursor_x >= 16) ? (st.cursor_x - 16) : 0;
                dirty = true;
            } else if (key == 'd' || key == 'D') {
                st.cursor_x += 16;
                dirty = true;
            }
        }

        if (dirty && !should_quit) {
            render_desktop(&st);
        }
    }

    (void)user_print("[DOS DESKTOP] Input Event Routed To Active Window (Events=");
    user_print_dec(st.routed_events);
    (void)user_print(", ActiveWin=");
    user_print_dec(st.active_window);
    (void)user_print(", Clicks=");
    user_print_dec(st.action_clicks);
    user_println(")");
    user_println("[DOS DESKTOP] Exiting Cleanly");
    return 0;
}
