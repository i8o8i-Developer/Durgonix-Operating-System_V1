#include "DesktopInternal.h"

void sysmon_sample(DesktopState *st, bool force) {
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

void draw_sysmon_interior(DesktopState *st) {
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

    gfx_fill_rect(s, ix, iy + 5, 6, 6, green);
    gfx_draw_text(s, ix + 12, iy + 4, "LIVE HARDWARE & KERNEL TELEMETRY", green, win_bg, false, 1);

    char up_buf[36];
    char num[24];
    uint64_t total_sec = mi->uptime_ms / 1000ULL;
    (void)user_strcpy_bounded(up_buf, "UP: ", sizeof(up_buf));
    desktop_u64_to_dec(total_sec / 60ULL, num, sizeof(num));
    desktop_str_append(up_buf, sizeof(up_buf), num);
    desktop_str_append(up_buf, sizeof(up_buf), "m ");
    desktop_u64_to_dec2(total_sec % 60ULL, num, sizeof(num));
    desktop_str_append(up_buf, sizeof(up_buf), num);
    desktop_str_append(up_buf, sizeof(up_buf), "s");
    gfx_draw_text(s, ix + iw - ((int32_t)user_strlen(up_buf) * 8), iy + 4, up_buf, cyan, win_bg, false, 1);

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

    gfx_draw_text(s, left_x + 10, card_y + 8, (half_w < 236) ? "RAM" : "PHYSICAL RAM", muted, card_bg, false, 1);
    char ram_str[32];
    ram_str[0] = '\0';
    desktop_u64_to_dec(used_mib, num, sizeof(num)); desktop_str_append(ram_str, sizeof(ram_str), num);
    desktop_str_append(ram_str, sizeof(ram_str), "/");
    desktop_u64_to_dec(total_mib, num, sizeof(num)); desktop_str_append(ram_str, sizeof(ram_str), num);
    desktop_str_append(ram_str, sizeof(ram_str), "M (");
    desktop_u64_to_dec(ram_pct, num, sizeof(num)); desktop_str_append(ram_str, sizeof(ram_str), num);
    desktop_str_append(ram_str, sizeof(ram_str), "%)");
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
    desktop_u64_to_dec(mi->free_frames, num, sizeof(num)); desktop_str_append(sub1, sizeof(sub1), num);
    desktop_str_append(sub1, sizeof(sub1), "  Alloc:");
    desktop_u64_to_dec(mi->allocated_frames, num, sizeof(num)); desktop_str_append(sub1, sizeof(sub1), num);
    gfx_draw_text(s, left_x + 10, card_y + 48, sub1, muted, card_bg, false, 1);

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
    desktop_ipv4_to_str(ni->local_ip, ip_tmp, sizeof(ip_tmp)); desktop_str_append(ip_line, sizeof(ip_line), ip_tmp);
    gfx_draw_text(s, right_x + 10, card_y + 28, ip_line, white, card_bg, false, 1);

    char tx_line[40];
    (void)user_strcpy_bounded(tx_line, "TX:", sizeof(tx_line));
    desktop_u64_to_dec(ni->tx_packets, num, sizeof(num)); desktop_str_append(tx_line, sizeof(tx_line), num);
    desktop_str_append(tx_line, sizeof(tx_line), "  RX:");
    desktop_u64_to_dec(ni->rx_packets, num, sizeof(num)); desktop_str_append(tx_line, sizeof(tx_line), num);
    gfx_draw_text(s, right_x + 10, card_y + 48, tx_line, cyan, card_bg, false, 1);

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
    desktop_u64_to_dec(heap_used_kib, num, sizeof(num)); desktop_str_append(heap_str, sizeof(heap_str), num);
    desktop_str_append(heap_str, sizeof(heap_str), "/");
    desktop_u64_to_dec(heap_tot_kib, num, sizeof(num)); desktop_str_append(heap_str, sizeof(heap_str), num);
    desktop_str_append(heap_str, sizeof(heap_str), " KiB (");
    desktop_u64_to_dec(heap_pct, num, sizeof(num)); desktop_str_append(heap_str, sizeof(heap_str), num);
    desktop_str_append(heap_str, sizeof(heap_str), "%)");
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

    gfx_draw_text(s, ix, win->y + win->h - 26, (iw < 520) ? "Auto-Refresh: 1s" : "Auto-Refresh: 1s Active  |  Green=Heap  Cyan=RAM", muted, win_bg, false, 1);
    int32_t bx = win->x + win->w - 134;
    int32_t by = win->y + win->h - 34;
    gfx_fill_rect(s, bx, by, 120, 26, gfx_rgb(s, 37U, 99U, 235U));
    gfx_draw_rect(s, bx, by, 120, 26, cyan);
    gfx_draw_text(s, bx + 32, by + 9, "Refresh", white, win_bg, false, 1);
}

void draw_network_interior(DesktopState *st) {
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

    gfx_draw_text(s, ix + 12, iy + 12, "INTEL E1000 / E1000E GIGABIT ADAPTER", green, card_bg, false, 1);

    char val[32];
    gfx_draw_text(s, ix + 12, iy + 36, "Link Status :", muted, card_bg, false, 1);
    gfx_draw_text(s, ix + 136, iy + 36, ni->link_up ? "UP (1000 Mbps Full)" : "DOWN", green, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 56, "IPv4 Address:", muted, card_bg, false, 1);
    desktop_ipv4_to_str(ni->local_ip, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 56, val, white, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 76, "Gateway     :", muted, card_bg, false, 1);
    desktop_ipv4_to_str(ni->gateway_ip, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 76, val, white, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 96, "DNS Server  :", muted, card_bg, false, 1);
    desktop_ipv4_to_str(ni->dns_ip, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 96, val, white, card_bg, false, 1);

    gfx_draw_text(s, ix + 12, iy + 116, "MAC Address :", muted, card_bg, false, 1);
    desktop_mac_to_str(ni->mac, val, sizeof(val));
    gfx_draw_text(s, ix + 136, iy + 116, val, cyan, card_bg, false, 1);

    char num[16];
    char pkt[40];
    (void)user_strcpy_bounded(pkt, "TX=", sizeof(pkt));
    desktop_u64_to_dec(ni->tx_packets, num, sizeof(num)); desktop_str_append(pkt, sizeof(pkt), num);
    desktop_str_append(pkt, sizeof(pkt), "  RX=");
    desktop_u64_to_dec(ni->rx_packets, num, sizeof(num)); desktop_str_append(pkt, sizeof(pkt), num);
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
