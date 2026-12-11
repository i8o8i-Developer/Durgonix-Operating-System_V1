#include "DesktopInternal.h"

static DesktopState g_desktop;

static void present_window_motion_dirty(DesktopState *st,
                                        int32_t ox,
                                        int32_t oy,
                                        int32_t ow,
                                        int32_t oh,
                                        int32_t ocx,
                                        int32_t ocy,
                                        const WmWindow *nw) {
    int32_t ux0 = (ox < nw->x) ? ox : nw->x;
    int32_t uy0 = (oy < nw->y) ? oy : nw->y;
    int32_t ux1 = ((ox + ow + 4) > (nw->x + nw->w + 4)) ? (ox + ow + 4) : (nw->x + nw->w + 4);
    int32_t uy1 = ((oy + oh + 4) > (nw->y + nw->h + 4)) ? (oy + oh + 4) : (nw->y + nw->h + 4);
    if (ocx < ux0) {
        ux0 = ocx;
    }
    if (ocy < uy0) {
        uy0 = ocy;
    }
    if ((ocx + CURSOR_W) > ux1) {
        ux1 = ocx + CURSOR_W;
    }
    if ((ocy + CURSOR_H) > uy1) {
        uy1 = ocy + CURSOR_H;
    }
    if (st->cursor_x < ux0) {
        ux0 = st->cursor_x;
    }
    if (st->cursor_y < uy0) {
        uy0 = st->cursor_y;
    }
    if ((st->cursor_x + CURSOR_W) > ux1) {
        ux1 = st->cursor_x + CURSOR_W;
    }
    if ((st->cursor_y + CURSOR_H) > uy1) {
        uy1 = st->cursor_y + CURSOR_H;
    }
    wm_render_desktop_dirty(st, ux0, uy0, ux1 - ux0, uy1 - uy0);
}

static void init_workspace_layout(DesktopState *st, int32_t fb_w, int32_t fb_h) {
    int32_t dock_y = fb_h - 54;
    int32_t dock_x0 = ((fb_w - 708) / 2) + 10;

    (void)user_strcpy_bounded(st->term_cwd, "/", sizeof(st->term_cwd));
    (void)user_strcpy_bounded(st->exp_dir, "/", sizeof(st->exp_dir));
    (void)user_strcpy_bounded(st->net_status_line, "Ready For Network Diagnostics", sizeof(st->net_status_line));
    st->term_count = 0U;
    st->term_input_len = 0U;
    st->term_input[0] = '\0';
    st->selected_icon = -1;
    st->exp_last_clicked = -1;
    st->title_last_win = -1;
    st->file_create_seq = 0U;
    st->dir_create_seq = 0U;

    int32_t work_h = fb_h - TOP_BAR_HEIGHT - 84;
    int32_t desk_x = 108;
    int32_t avail_w = fb_w - desk_x - 16;
    int32_t gap = 12;
    int32_t term_w = (avail_w * 40) / 100;
    int32_t right_x = desk_x + term_w + gap;
    int32_t right_w = avail_w - term_w - gap;
    int32_t sys_h = (work_h < 660) ? 284 : 300;
    int32_t exp_h = work_h - sys_h - gap;
    int32_t net_w = (fb_w < 1100) ? 460 : 500;
    int32_t net_h = (fb_h < 780) ? 280 : 300;
    int32_t ed_w = (fb_w < 1100) ? 540 : 620;
    int32_t ed_h = (fb_h < 780) ? 380 : 440;

    st->windows[0] = (WmWindow){.id = 0U, .title = "DOS Terminal",   .open = true,  .maximized = false, .x = desk_x,  .y = 46,               .w = term_w,  .h = work_h, .min_w = 300, .min_h = 220};
    st->windows[1] = (WmWindow){.id = 1U, .title = "System Monitor", .open = true,  .maximized = false, .x = right_x, .y = 46,               .w = right_w, .h = sys_h,  .min_w = 340, .min_h = 240};
    st->windows[2] = (WmWindow){.id = 2U, .title = "File Explorer",  .open = true,  .maximized = false, .x = right_x, .y = 46 + sys_h + gap, .w = right_w, .h = exp_h,  .min_w = 420, .min_h = 250};
    st->windows[3] = (WmWindow){.id = 3U, .title = "Network Center", .open = false, .maximized = false, .x = (fb_w - net_w) / 2, .y = (fb_h - net_h) / 2, .w = net_w, .h = net_h, .min_w = 400, .min_h = 260};
    st->windows[4] = (WmWindow){.id = 4U, .title = "Text Editor",    .open = false, .maximized = false, .x = (fb_w - ed_w) / 2,  .y = (fb_h - ed_h) / 2,  .w = ed_w,  .h = ed_h,  .min_w = 360, .min_h = 240};
    st->windows[5] = (WmWindow){.id = 5U, .title = "Calculator",     .open = false, .maximized = false, .x = (fb_w - 300) / 2,   .y = (fb_h - 360) / 2,   .w = 300,   .h = 360,   .min_w = 240, .min_h = 280};

    st->z_order[0] = 5U;
    st->z_order[1] = 4U;
    st->z_order[2] = 3U;
    st->z_order[3] = 2U;
    st->z_order[4] = 1U;
    st->z_order[5] = 0U;
    st->active_window = 0U;
    st->dragging_window = -1;
    st->resizing_window = -1;

    st->dock[0] = (DockButton){.x = dock_x0,       .y = dock_y, .w = 104, .h = 32, .label = "Terminal"};
    st->dock[1] = (DockButton){.x = dock_x0 + 112, .y = dock_y, .w = 96,  .h = 32, .label = "SysMon"};
    st->dock[2] = (DockButton){.x = dock_x0 + 216, .y = dock_y, .w = 124, .h = 32, .label = "Explorer"};
    st->dock[3] = (DockButton){.x = dock_x0 + 348, .y = dock_y, .w = 100, .h = 32, .label = "Network"};
    st->dock[4] = (DockButton){.x = dock_x0 + 456, .y = dock_y, .w = 104, .h = 32, .label = "Editor"};
    st->dock[5] = (DockButton){.x = dock_x0 + 568, .y = dock_y, .w = 120, .h = 32, .label = "Calculator"};

    st->icons[0] = (DesktopIcon){.x = 14, .y = 44,  .w = 88, .h = 64, .target_win = 2U, .label = "Files"};
    st->icons[1] = (DesktopIcon){.x = 14, .y = 116, .w = 88, .h = 64, .target_win = 0U, .label = "Terminal"};
    st->icons[2] = (DesktopIcon){.x = 14, .y = 188, .w = 88, .h = 64, .target_win = 1U, .label = "SysMon"};
    st->icons[3] = (DesktopIcon){.x = 14, .y = 260, .w = 88, .h = 64, .target_win = 3U, .label = "Network"};
    st->icons[4] = (DesktopIcon){.x = 14, .y = 332, .w = 88, .h = 64, .target_win = 4U, .label = "Editor"};
    st->icons[5] = (DesktopIcon){.x = 14, .y = 404, .w = 88, .h = 64, .target_win = 5U, .label = "Calc"};

    sysmon_sample(st, true);
    explorer_navigate(st, "/", false);
    editor_init_default(st);
    calc_init(st);
    term_push_line(st, "Durgonix OS V1.0 — Integrated Desktop Workspace");
    term_push_line(st, "Type 'help' For File, Editor, Calc & System Commands.");
}

static void handle_window_click(DesktopState *st, WmWindow *w, uint32_t widx, int32_t ex, int32_t ey) {
    wm_bring_to_front(st, widx);

    /* Close Button [X] */
    if (desktop_point_in_rect(ex, ey, w->x + w->w - 26, w->y + 2, 24, 24)) {
        w->open = false;
        wm_render_desktop_full(st);
        return;
    }

    /* Maximize / Restore Button [+] */
    if (desktop_point_in_rect(ex, ey, w->x + w->w - 50, w->y + 2, 22, 24)) {
        wm_toggle_maximize(st, widx);
        wm_render_desktop_full(st);
        return;
    }

    /* Live Resize Grip (Bottom-Right Corner, Right Border, Or Bottom Border) */
    if (!w->maximized) {
        bool near_right = (ex >= (w->x + w->w - 8));
        bool near_bottom = (ey >= (w->y + w->h - 8));
        bool near_corner = (ex >= (w->x + w->w - 16) && ey >= (w->y + w->h - 16));
        if (near_corner || (near_right && ey > (w->y + WM_TITLEBAR_HEIGHT)) || near_bottom) {
            st->resizing_window = (int32_t)widx;
            st->resize_edges = near_corner ? WM_RESIZE_CORNER : (near_right ? WM_RESIZE_RIGHT : WM_RESIZE_BOTTOM);
            st->resize_start_x = ex;
            st->resize_start_y = ey;
            st->resize_orig_w = w->w;
            st->resize_orig_h = w->h;
            wm_render_desktop_full(st);
            return;
        }
    }

    /* Titlebar Double-Click Maximize Or Drag */
    if (desktop_point_in_rect(ex, ey, w->x, w->y, w->w - 52, WM_TITLEBAR_HEIGHT)) {
        uint64_t now_ms = st->last_mem.uptime_ms;
        DosMemInfo mi_t;
        if (dos_meminfo(&mi_t) == SYSCALL_OK) {
            now_ms = mi_t.uptime_ms;
        }
        if ((int32_t)widx == st->title_last_win && now_ms <= (st->title_last_click_ms + 800ULL)) {
            st->title_last_win = -1;
            wm_toggle_maximize(st, widx);
            wm_render_desktop_full(st);
            return;
        }
        st->title_last_win = (int32_t)widx;
        st->title_last_click_ms = now_ms;
        if (!w->maximized) {
            st->dragging_window = (int32_t)widx;
            st->drag_off_x = ex - w->x;
            st->drag_off_y = ey - w->y;
        }
        wm_render_desktop_full(st);
        return;
    }

    if (widx == 1U && desktop_point_in_rect(ex, ey, w->x + w->w - 134, w->y + w->h - 36, 120, 26)) {
        sysmon_sample(st, true);
    } else if (widx == 2U) {
        ExplorerLayout lay;
        explorer_compute_layout(w, &lay);
        int32_t fx = lay.ix;
        int32_t tb_y = lay.tb_y;
        int32_t body_y = lay.body_y;
        int32_t body_h = lay.body_h;
        int32_t side_w = lay.side_w;
        int32_t insp_w = lay.insp_w;
        int32_t list_x = lay.list_x;
        int32_t list_w = lay.list_w;
        int32_t insp_x = lay.insp_x;

        if (desktop_point_in_rect(ex, ey, fx + 6, tb_y + 4, 40, 22)) {
            if (st->exp_hist_count > 0U) {
                st->exp_hist_count--;
                explorer_navigate(st, st->exp_hist[st->exp_hist_count], false);
            }
        } else if (desktop_point_in_rect(ex, ey, fx + 50, tb_y + 4, 28, 22)) {
            explorer_navigate(st, "..", true);
        } else if (desktop_point_in_rect(ex, ey, fx + 82, tb_y + 4, 32, 22)) {
            explorer_navigate(st, st->exp_dir, false);
        } else if (desktop_point_in_rect(ex, ey, fx + 118, tb_y + 4, 48, 22)) {
            explorer_create_new_file(st);
        } else if (desktop_point_in_rect(ex, ey, fx + 170, tb_y + 4, 42, 22)) {
            explorer_create_new_dir(st);
        } else if (desktop_point_in_rect(ex, ey, fx + 216, tb_y + 4, 34, 22)) {
            explorer_delete_selected(st);
        } else if (desktop_point_in_rect(ex, ey, fx, body_y, side_w, body_h)) {
            static const char *PLACE_PATHS[3] = {"/", "/System", "/User"};
            for (uint32_t p = 0U; p < 3U; p++) {
                int32_t py = body_y + 28 + ((int32_t)p * 30);
                if (desktop_point_in_rect(ex, ey, fx + 2, py, side_w - 4, 24)) {
                    explorer_navigate(st, PLACE_PATHS[p], true);
                    break;
                }
            }
        } else if (desktop_point_in_rect(ex, ey, list_x, body_y + 26, list_w, body_h - 26)) {
            int32_t clicked_row = (ey - (body_y + 26)) / 26;
            int32_t max_vis = (body_h > 32) ? ((body_h - 30) / 26) : 1;
            if (clicked_row >= 0 && (int64_t)clicked_row < st->exp_count && clicked_row < max_vis) {
                uint64_t now_ms = st->last_mem.uptime_ms;
                DosMemInfo mi_now;
                if (dos_meminfo(&mi_now) == SYSCALL_OK) {
                    now_ms = mi_now.uptime_ms;
                }
                bool is_double = (clicked_row == st->exp_last_clicked && now_ms <= (st->exp_last_click_ms + 1200ULL));
                st->exp_selected = clicked_row;
                st->exp_last_clicked = clicked_row;
                st->exp_last_click_ms = now_ms;
                explorer_refresh_selection_preview(st);
                if (is_double) {
                    st->exp_last_clicked = -1;
                    explorer_open_selected(st);
                }
            }
        } else if (desktop_point_in_rect(ex, ey, insp_x + 12, body_y + body_h - 34, insp_w - 24, 26)) {
            explorer_open_selected(st);
        }
    } else if (widx == 3U) {
        int32_t nx = w->x + 12;
        int32_t b_y = w->y + w->h - 40;
        if (desktop_point_in_rect(ex, ey, nx, b_y, 176, 28)) {
            uint32_t rtt = 0U;
            if (dos_net_ping(st->last_net.gateway_ip, &rtt) == SYSCALL_OK) {
                char num[16];
                (void)user_strcpy_bounded(st->net_status_line, "Gateway Ping OK: RTT=", sizeof(st->net_status_line));
                desktop_u64_to_dec(rtt, num, sizeof(num));
                desktop_str_append(st->net_status_line, sizeof(st->net_status_line), num);
                desktop_str_append(st->net_status_line, sizeof(st->net_status_line), " ms");
            } else {
                (void)user_strcpy_bounded(st->net_status_line, "Gateway Ping Timed Out", sizeof(st->net_status_line));
            }
            sysmon_sample(st, true);
        } else if (desktop_point_in_rect(ex, ey, nx + 188, b_y, 176, 28)) {
            DosProcessStatus nst;
            user_memzero(&nst, sizeof(nst));
            if (dos_exec("/System/NetTest.elf", &nst) == SYSCALL_OK && nst.exit_code == 0LL) {
                (void)user_strcpy_bounded(st->net_status_line, "NetTest.elf PASS (ICMP/UDP/TCP/DNS)", sizeof(st->net_status_line));
            } else {
                (void)user_strcpy_bounded(st->net_status_line, "ICMP OK; Echo Test Needs make test Daemon", sizeof(st->net_status_line));
            }
            sysmon_sample(st, true);
        }
    } else if (widx == 4U) {
        editor_handle_click(st, ex, ey);
    } else if (widx == 5U) {
        calc_handle_click(st, ex, ey);
    }

    wm_render_desktop_full(st);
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

    bool first_verify = true;
    bool internal_shell_exit = false;
    while (!internal_shell_exit) {
        play_login_screen(st);
        init_workspace_layout(st, fb_w, fb_h);
        wm_render_desktop_full(st);

        if (first_verify) {
            first_verify = false;
            bool px_ok = wm_verify_rendered_pixels(st);
            (void)user_print("[DOS DESKTOP] Rendered Desktop, Dock, Terminal, And Cursor (PixelVerify=");
            (void)user_print(px_ok ? "PASS" : "FAIL");
            user_println(")");
            if (!px_ok) {
                return 2;
            }
        }

        bool want_logout = false;
        DosInputEvent pending_ev;
        bool has_pending = false;
        user_memzero(&pending_ev, sizeof(pending_ev));
        while (!internal_shell_exit && !want_logout) {
            DosInputEvent ev;
            if (!wm_poll_coalesced_event(st, &ev, 50ULL, &pending_ev, &has_pending)) {
                uint32_t prev_cnt = st->hist_count;
                uint64_t prev_ts = st->last_sample_ms;
                uint64_t prev_rtc_ms = st->cached_rtc_ms;
                sysmon_sample(st, false);
                wm_refresh_rtc_cache(st, false);
                if ((st->last_sample_ms != prev_ts || st->hist_count != prev_cnt) && st->windows[1].open) {
                    const WmWindow *sw = &st->windows[1];
                    wm_render_desktop_dirty(st, sw->x, sw->y, sw->w + 4, sw->h + 4);
                }
                if (st->cached_rtc_ms != prev_rtc_ms) {
                    wm_render_desktop_dirty(st, fb_w - 372, 8, 108, 22);
                }
                continue;
            }

            st->routed_events++;

            if (ev.type == DOS_INPUT_MOUSE_MOVE) {
                if (st->resizing_window >= 0 && st->resizing_window < (int32_t)WM_WINDOW_COUNT) {
                    WmWindow *rw = &st->windows[st->resizing_window];
                    int32_t old_rw = rw->w;
                    int32_t old_rh = rw->h;
                    int32_t old_cx = st->cursor_x;
                    int32_t old_cy = st->cursor_y;

                    if ((st->resize_edges & WM_RESIZE_RIGHT) != 0U) {
                        int32_t nw = st->resize_orig_w + (ev.x - st->resize_start_x);
                        int32_t max_w = fb_w - rw->x - 6;
                        if (nw < rw->min_w) {
                            nw = rw->min_w;
                        }
                        if (nw > max_w) {
                            nw = max_w;
                        }
                        rw->w = nw;
                    }
                    if ((st->resize_edges & WM_RESIZE_BOTTOM) != 0U) {
                        int32_t nh = st->resize_orig_h + (ev.y - st->resize_start_y);
                        int32_t max_h = fb_h - rw->y - 68;
                        if (nh < rw->min_h) {
                            nh = rw->min_h;
                        }
                        if (nh > max_h) {
                            nh = max_h;
                        }
                        rw->h = nh;
                    }
                    rw->maximized = false;
                    st->cursor_x = ev.x;
                    st->cursor_y = ev.y;
                    present_window_motion_dirty(st, rw->x, rw->y, old_rw, old_rh, old_cx, old_cy, rw);
                } else if (st->dragging_window >= 0 && st->dragging_window < (int32_t)WM_WINDOW_COUNT) {
                    WmWindow *dw = &st->windows[st->dragging_window];
                    int32_t old_wx = dw->x;
                    int32_t old_wy = dw->y;
                    int32_t old_cx = st->cursor_x;
                    int32_t old_cy = st->cursor_y;

                    dw->x = ev.x - st->drag_off_x;
                    dw->y = ev.y - st->drag_off_y;
                    if (dw->x < -(dw->w - 80)) {
                        dw->x = -(dw->w - 80);
                    }
                    if (dw->x > (fb_w - 80)) {
                        dw->x = fb_w - 80;
                    }
                    if (dw->y < TOP_BAR_HEIGHT + 4) {
                        dw->y = TOP_BAR_HEIGHT + 4;
                    }
                    if (dw->y > (fb_h - 60)) {
                        dw->y = fb_h - 60;
                    }
                    st->cursor_x = ev.x;
                    st->cursor_y = ev.y;
                    present_window_motion_dirty(st, old_wx, old_wy, dw->w, dw->h, old_cx, old_cy, dw);
                } else {
                    wm_move_cursor(st, ev.x, ev.y);
                }
                continue;
            }

            if (ev.type == DOS_INPUT_MOUSE_BUTTON) {
                st->cursor_x = ev.x;
                st->cursor_y = ev.y;
                if (ev.pressed == 0U) {
                    st->dragging_window = -1;
                    st->resizing_window = -1;
                    continue;
                }

                if (ev.y < TOP_BAR_HEIGHT) {
                    if (desktop_point_in_rect(ev.x, ev.y, TOP_BTN_LOGOUT_X(fb_w), 0, TOP_BTN_W_LOGOUT, TOP_BAR_HEIGHT)) {
                        user_println("[DOS DESKTOP] User Signed Out");
                        want_logout = true;
                    } else if (desktop_point_in_rect(ev.x, ev.y, TOP_BTN_REBOOT_X(fb_w), 0, TOP_BTN_W_REBOOT, TOP_BAR_HEIGHT)) {
                        dos_reboot();
                    } else if (desktop_point_in_rect(ev.x, ev.y, TOP_BTN_POWER_X(fb_w), 0, TOP_BTN_W_POWER, TOP_BAR_HEIGHT)) {
                        dos_poweroff();
                    }
                    continue;
                }

                bool handled_dock = false;
                for (uint32_t d = 0U; d < DOCK_ITEM_COUNT; d++) {
                    if (desktop_point_in_rect(ev.x, ev.y, st->dock[d].x, st->dock[d].y, st->dock[d].w, st->dock[d].h)) {
                        handled_dock = true;
                        wm_bring_to_front(st, d);
                        wm_render_desktop_full(st);
                        break;
                    }
                }
                if (handled_dock) {
                    continue;
                }

                bool hit_window = false;
                for (int32_t z = (int32_t)WM_WINDOW_COUNT - 1; z >= 0; z--) {
                    uint32_t widx = st->z_order[z];
                    WmWindow *w = &st->windows[widx];
                    if (w->open && desktop_point_in_rect(ev.x, ev.y, w->x, w->y, w->w, w->h)) {
                        hit_window = true;
                        handle_window_click(st, w, widx, ev.x, ev.y);
                        break;
                    }
                }
                if (hit_window) {
                    continue;
                }

                st->selected_icon = -1;
                for (uint32_t ic = 0U; ic < DESKTOP_ICON_COUNT; ic++) {
                    const DesktopIcon *di = &st->icons[ic];
                    if (desktop_point_in_rect(ev.x, ev.y, di->x, di->y, di->w, di->h)) {
                        st->selected_icon = (int32_t)ic;
                        wm_bring_to_front(st, di->target_win);
                        break;
                    }
                }
                wm_render_desktop_full(st);
                continue;
            }

            if (ev.type == DOS_INPUT_KEY && ev.pressed != 0U) {
                char key = (char)ev.ascii;
                if (key == '\t') {
                    wm_bring_to_front(st, (st->active_window + 1U) % WM_WINDOW_COUNT);
                    wm_render_desktop_full(st);
                    continue;
                }

                if (st->windows[0].open && st->active_window == 0U) {
                    const WmWindow *tw = &st->windows[0];
                    if (key == '\n') {
                        term_exec_command(st, &want_logout, &internal_shell_exit);
                        if (!internal_shell_exit && !want_logout) {
                            if (!st->windows[0].open || st->active_window != 0U) {
                                wm_render_desktop_full(st);
                            } else {
                                wm_render_desktop_dirty(st, tw->x, tw->y, tw->w + 4, tw->h + 4);
                            }
                        }
                    } else if (key == '\b' || ev.ascii == 0x7FU) {
                        if (st->term_input_len > 0U) {
                            st->term_input[--st->term_input_len] = '\0';
                            wm_render_desktop_dirty(st, tw->x, tw->y, tw->w + 4, tw->h + 4);
                        }
                    } else if (ev.ascii >= 0x20U && ev.ascii <= 0x7EU && (st->term_input_len + 1U) < TERM_INPUT_MAX) {
                        st->term_input[st->term_input_len++] = key;
                        st->term_input[st->term_input_len] = '\0';
                        wm_render_desktop_dirty(st, tw->x, tw->y, tw->w + 4, tw->h + 4);
                    }
                } else if (st->windows[4].open && st->active_window == 4U) {
                    const WmWindow *ew = &st->windows[4];
                    editor_handle_key(st, ev.ascii);
                    wm_render_desktop_dirty(st, ew->x, ew->y, ew->w + 4, ew->h + 4);
                } else if (st->windows[5].open && st->active_window == 5U) {
                    const WmWindow *cw = &st->windows[5];
                    calc_handle_key(st, ev.ascii);
                    wm_render_desktop_dirty(st, cw->x, cw->y, cw->w + 4, cw->h + 4);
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
