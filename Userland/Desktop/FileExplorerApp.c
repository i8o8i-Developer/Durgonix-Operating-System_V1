#include "DesktopInternal.h"

void explorer_compute_layout(const WmWindow *win, ExplorerLayout *out) {
    out->ix = win->x + 8;
    out->iy = win->y + WM_TITLEBAR_HEIGHT + 4;
    out->iw = win->w - 16;
    out->tb_y = out->iy + 2;
    out->body_y = out->tb_y + 36;
    out->body_h = win->h - WM_TITLEBAR_HEIGHT - 70;
    out->side_w = (out->iw < 540) ? 116 : 126;
    out->insp_w = (out->iw < 540) ? 172 : 200;
    out->list_x = out->ix + out->side_w + 6;
    out->list_w = out->iw - out->side_w - out->insp_w - 12;
    out->insp_x = out->list_x + out->list_w + 6;
}

void explorer_refresh_selection_preview(DesktopState *st) {
    st->exp_preview[0] = '\0';
    if (st->exp_selected < 0 || (int64_t)st->exp_selected >= st->exp_count) {
        (void)user_strcpy_bounded(st->exp_preview, "Select File Or Dir", sizeof(st->exp_preview));
        return;
    }
    const DosDirEntry *ent = &st->exp_entries[st->exp_selected];
    char full_path[TERM_CWD_MAX];
    desktop_resolve_vfs_path(st->exp_dir, ent->name, full_path, sizeof(full_path));

    if (ent->node_type == DOS_USER_NODE_DIR) {
        (void)user_strcpy_bounded(st->exp_preview, "DFS V1 Folder\nDouble-Click Or\nClick Open Folder.", sizeof(st->exp_preview));
    } else if (user_strcmp(full_path, "/System/Shell.elf") == 0) {
        (void)user_strcpy_bounded(st->exp_preview, "Serial CLI Shell\nOpens Built-In\nDOS Terminal App.", sizeof(st->exp_preview));
    } else if (user_strcmp(full_path, "/System/Desktop.elf") == 0) {
        (void)user_strcpy_bounded(st->exp_preview, "Graphical Desktop\nSession Already\nRunning.", sizeof(st->exp_preview));
    } else if (desktop_str_ends_with(ent->name, ".elf")) {
        (void)user_strcpy_bounded(st->exp_preview, "ELF64 Ring-3 App\nDouble-Click Or\nClick Run Program.", sizeof(st->exp_preview));
    } else {
        int64_t got = dos_fs_read(full_path, st->exp_preview, sizeof(st->exp_preview) - 1U);
        if (got < 0LL) {
            (void)user_strcpy_bounded(st->exp_preview, "(Unreadable File)", sizeof(st->exp_preview));
        } else if (got == 0LL) {
            (void)user_strcpy_bounded(st->exp_preview, "(Empty Text File)\nClick Edit File.", sizeof(st->exp_preview));
        } else {
            st->exp_preview[(size_t)got] = '\0';
        }
    }
}

void explorer_navigate(DesktopState *st, const char *path, bool record_hist) {
    char target[TERM_CWD_MAX];
    desktop_resolve_vfs_path(st->exp_dir, path, target, sizeof(target));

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
    (void)user_strcpy_bounded(st->exp_status, "DFS V1 | Path: ", sizeof(st->exp_status));
    desktop_str_append(st->exp_status, sizeof(st->exp_status), target);
    desktop_str_append(st->exp_status, sizeof(st->exp_status), " (");
    desktop_u64_to_dec((uint64_t)cnt, num, sizeof(num));
    desktop_str_append(st->exp_status, sizeof(st->exp_status), num);
    desktop_str_append(st->exp_status, sizeof(st->exp_status), " Items)");
}

void explorer_open_selected(DesktopState *st) {
    if (st->exp_selected < 0 || (int64_t)st->exp_selected >= st->exp_count) {
        return;
    }
    const DosDirEntry *ent = &st->exp_entries[st->exp_selected];
    char full_path[TERM_CWD_MAX];
    desktop_resolve_vfs_path(st->exp_dir, ent->name, full_path, sizeof(full_path));

    if (ent->node_type == DOS_USER_NODE_DIR) {
        explorer_navigate(st, full_path, true);
        return;
    }

    if (desktop_str_ends_with(ent->name, ".elf")) {
        if (user_strcmp(full_path, "/System/Shell.elf") == 0) {
            wm_bring_to_front(st, 0U);
            (void)user_strcpy_bounded(st->exp_status, "Opened Built-In DOS Terminal", sizeof(st->exp_status));
            return;
        }
        if (user_strcmp(full_path, "/System/Desktop.elf") == 0) {
            (void)user_strcpy_bounded(st->exp_status, "Desktop Session Already Active", sizeof(st->exp_status));
            return;
        }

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
            desktop_u64_to_dec(st_run.fault_vector, num, sizeof(num));
            desktop_str_append(line, sizeof(line), num);
        } else {
            (void)user_strcpy_bounded(line, ent->name, sizeof(line));
            desktop_str_append(line, sizeof(line), " Exited Code=");
            desktop_i64_to_dec(st_run.exit_code, num, sizeof(num));
            desktop_str_append(line, sizeof(line), num);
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
    editor_open_file(st, full_path);
    wm_bring_to_front(st, 4U);
    (void)user_strcpy_bounded(st->exp_status, "Opened In Text Editor", sizeof(st->exp_status));
}

void explorer_create_new_file(DesktopState *st) {
    char num[12];
    char name[32];
    char full_path[TERM_CWD_MAX];
    const char *dir = (user_strcmp(st->exp_dir, "/System") == 0) ? "/User" : st->exp_dir;
    st->file_create_seq++;
    (void)user_strcpy_bounded(name, "File", sizeof(name));
    desktop_u64_to_dec((uint64_t)st->file_create_seq, num, sizeof(num));
    desktop_str_append(name, sizeof(name), num);
    desktop_str_append(name, sizeof(name), ".txt");
    desktop_resolve_vfs_path(dir, name, full_path, sizeof(full_path));

    const char *seed = "New File Created In Durgonix OS File Explorer.\n";
    if (dos_fs_write(full_path, seed, user_strlen(seed)) < 0LL) {
        (void)user_strcpy_bounded(st->exp_status, "Error: Could Not Create File", sizeof(st->exp_status));
        return;
    }
    explorer_navigate(st, dir, false);
    for (int64_t r = 0LL; r < st->exp_count; r++) {
        if (user_strcmp(st->exp_entries[r].name, name) == 0) {
            st->exp_selected = (int32_t)r;
            explorer_refresh_selection_preview(st);
            break;
        }
    }
    (void)user_strcpy_bounded(st->exp_status, "Created ", sizeof(st->exp_status));
    desktop_str_append(st->exp_status, sizeof(st->exp_status), full_path);
}

void explorer_create_new_dir(DesktopState *st) {
    char num[12];
    char name[32];
    char full_path[TERM_CWD_MAX];
    const char *dir = (user_strcmp(st->exp_dir, "/System") == 0) ? "/User" : st->exp_dir;
    st->dir_create_seq++;
    (void)user_strcpy_bounded(name, "Folder", sizeof(name));
    desktop_u64_to_dec((uint64_t)st->dir_create_seq, num, sizeof(num));
    desktop_str_append(name, sizeof(name), num);
    desktop_resolve_vfs_path(dir, name, full_path, sizeof(full_path));

    if (dos_fs_mkdir(full_path) != SYSCALL_OK) {
        (void)user_strcpy_bounded(st->exp_status, "Error: Could Not Create Folder", sizeof(st->exp_status));
        return;
    }
    explorer_navigate(st, dir, false);
    (void)user_strcpy_bounded(st->exp_status, "Created ", sizeof(st->exp_status));
    desktop_str_append(st->exp_status, sizeof(st->exp_status), full_path);
}

void explorer_delete_selected(DesktopState *st) {
    if (st->exp_selected < 0 || (int64_t)st->exp_selected >= st->exp_count) {
        return;
    }
    const DosDirEntry *ent = &st->exp_entries[st->exp_selected];
    char full_path[TERM_CWD_MAX];
    desktop_resolve_vfs_path(st->exp_dir, ent->name, full_path, sizeof(full_path));

    if (dos_fs_remove(full_path) != SYSCALL_OK) {
        (void)user_strcpy_bounded(st->exp_status, "Protected Or Non-Empty Item", sizeof(st->exp_status));
        return;
    }
    explorer_navigate(st, st->exp_dir, false);
    (void)user_strcpy_bounded(st->exp_status, "Deleted ", sizeof(st->exp_status));
    desktop_str_append(st->exp_status, sizeof(st->exp_status), full_path);
}

void draw_files_interior(DesktopState *st) {
    const WmWindow *win = &st->windows[2];
    if (!win->open) {
        return;
    }
    DosGfxSurface *s = &st->gfx;
    ExplorerLayout lay;
    explorer_compute_layout(win, &lay);
    int32_t ix = lay.ix;
    int32_t iy = lay.iy;
    int32_t iw = lay.iw;
    int32_t tb_y = lay.tb_y;
    int32_t body_y = lay.body_y;
    int32_t body_h = lay.body_h;
    int32_t side_w = lay.side_w;
    int32_t insp_w = lay.insp_w;
    int32_t list_x = lay.list_x;
    int32_t list_w = lay.list_w;
    int32_t insp_x = lay.insp_x;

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

    gfx_fill_rect(s, ix, tb_y, iw, 30, bar_bg);
    gfx_draw_rect(s, ix, tb_y, iw, 30, border);

    gfx_fill_rect(s, ix + 6, tb_y + 4, 40, 22, (st->exp_hist_count > 0U) ? btn_bg : gfx_rgb(s, 20U, 26U, 36U));
    gfx_draw_rect(s, ix + 6, tb_y + 4, 40, 22, border);
    gfx_draw_text(s, ix + 10, tb_y + 11, "Back", (st->exp_hist_count > 0U) ? white : muted, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 50, tb_y + 4, 28, 22, btn_bg);
    gfx_draw_rect(s, ix + 50, tb_y + 4, 28, 22, border);
    gfx_draw_text(s, ix + 56, tb_y + 11, "Up", white, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 82, tb_y + 4, 32, 22, btn_bg);
    gfx_draw_rect(s, ix + 82, tb_y + 4, 32, 22, border);
    gfx_draw_text(s, ix + 86, tb_y + 11, "Ref", cyan, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 118, tb_y + 4, 48, 22, gfx_rgb(s, 20U, 83U, 45U));
    gfx_draw_rect(s, ix + 118, tb_y + 4, 48, 22, green);
    gfx_draw_text(s, ix + 122, tb_y + 11, "+File", white, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 170, tb_y + 4, 42, 22, gfx_rgb(s, 30U, 64U, 136U));
    gfx_draw_rect(s, ix + 170, tb_y + 4, 42, 22, cyan);
    gfx_draw_text(s, ix + 174, tb_y + 11, "+Dir", white, bar_bg, false, 1);

    gfx_fill_rect(s, ix + 216, tb_y + 4, 34, 22, gfx_rgb(s, 127U, 29U, 29U));
    gfx_draw_rect(s, ix + 216, tb_y + 4, 34, 22, gfx_rgb(s, 248U, 113U, 113U));
    gfx_draw_text(s, ix + 221, tb_y + 11, "Del", white, bar_bg, false, 1);

    int32_t addr_x = ix + 256;
    int32_t addr_w = iw - 262;
    if (addr_w > 30) {
        gfx_fill_rect(s, addr_x, tb_y + 4, addr_w, 22, gfx_rgb(s, 9U, 13U, 20U));
        gfx_draw_rect(s, addr_x, tb_y + 4, addr_w, 22, border);
        char addr_txt[64];
        size_t max_addr = (size_t)((addr_w - 16) / 8);
        if (max_addr >= sizeof(addr_txt)) {
            max_addr = sizeof(addr_txt) - 1U;
        }
        (void)user_strcpy_bounded(addr_txt, "DFS:", sizeof(addr_txt));
        desktop_str_append(addr_txt, sizeof(addr_txt), st->exp_dir);
        addr_txt[max_addr] = '\0';
        gfx_draw_text(s, addr_x + 8, tb_y + 11, addr_txt, gold, bar_bg, false, 1);
    }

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
        wm_draw_folder_icon(s, ix + 8, py + 6, 1);
        gfx_draw_text(s, ix + 26, py + 8, PLACE_LABELS[p], p_act ? white : muted, pane_bg, false, 1);
    }

    gfx_fill_rect(s, list_x, body_y, list_w, body_h, pane_bg);
    gfx_draw_rect(s, list_x, body_y, list_w, body_h, border);
    gfx_fill_rect(s, list_x + 1, body_y + 1, list_w - 2, 22, bar_bg);
    bool show_type_col = (list_w >= 260);
    int32_t size_col_x = list_x + list_w - 54;
    int32_t type_col_x = list_x + list_w - 108;
    gfx_draw_text(s, list_x + 26, body_y + 8, "Name", muted, bar_bg, false, 1);
    if (show_type_col) {
        gfx_draw_text(s, type_col_x, body_y + 8, "Type", muted, bar_bg, false, 1);
    }
    gfx_draw_text(s, size_col_x, body_y + 8, "Size", muted, bar_bg, false, 1);
    gfx_draw_line(s, list_x, body_y + 23, list_x + list_w - 1, body_y + 23, border);

    int64_t max_vis = (body_h > 32) ? ((int64_t)(body_h - 30) / 26LL) : 1LL;
    int32_t name_right = show_type_col ? (type_col_x - 8) : (size_col_x - 8);
    size_t max_name = (name_right > (list_x + 34)) ? (size_t)((name_right - (list_x + 26)) / 8) + 1U : 9U;
    if (max_name > 24U) {
        max_name = 24U;
    }
    for (int64_t r = 0LL; r < st->exp_count && r < max_vis; r++) {
        int32_t ry = body_y + 26 + ((int32_t)r * 26);
        bool sel = ((int32_t)r == st->exp_selected);
        if (sel) {
            gfx_fill_rect(s, list_x + 2, ry, list_w - 4, 24, sel_bg);
        }

        const DosDirEntry *ent = &st->exp_entries[r];
        if (ent->node_type == DOS_USER_NODE_DIR) {
            wm_draw_folder_icon(s, list_x + 6, ry + 6, 1);
        } else if (desktop_str_ends_with(ent->name, ".elf")) {
            wm_draw_elf_icon(s, list_x + 6, ry + 6, 1);
        } else {
            wm_draw_doc_icon(s, list_x + 6, ry + 6, 1);
        }

        char short_name[24];
        (void)user_strcpy_bounded(short_name, ent->name, max_name);
        gfx_draw_text(s, list_x + 26, ry + 8, short_name, white, pane_bg, false, 1);

        if (show_type_col) {
            const char *kind = (ent->node_type == DOS_USER_NODE_DIR) ? "DIR"
                             : (desktop_str_ends_with(ent->name, ".elf") ? "ELF64" : "TEXT");
            gfx_draw_text(s, type_col_x, ry + 8, kind,
                          (ent->node_type == DOS_USER_NODE_DIR) ? gold : cyan, pane_bg, false, 1);
        }

        char sz[16];
        if (ent->node_type == DOS_USER_NODE_DIR) {
            (void)user_strcpy_bounded(sz, "<DIR>", sizeof(sz));
        } else {
            desktop_format_size_short(ent->size_bytes, sz, sizeof(sz));
        }
        gfx_draw_text(s, size_col_x, ry + 8, sz, muted, pane_bg, false, 1);
    }

    gfx_fill_rect(s, insp_x, body_y, insp_w, body_h, pane_bg);
    gfx_draw_rect(s, insp_x, body_y, insp_w, body_h, border);
    gfx_draw_text(s, insp_x + 10, body_y + 10, "INSPECTOR", muted, pane_bg, false, 1);

    if (st->exp_selected >= 0 && (int64_t)st->exp_selected < st->exp_count) {
        const DosDirEntry *sel_ent = &st->exp_entries[st->exp_selected];
        if (sel_ent->node_type == DOS_USER_NODE_DIR) {
            wm_draw_folder_icon(s, insp_x + 12, body_y + 28, 2);
        } else if (desktop_str_ends_with(sel_ent->name, ".elf")) {
            wm_draw_elf_icon(s, insp_x + 12, body_y + 28, 2);
        } else {
            wm_draw_doc_icon(s, insp_x + 12, body_y + 28, 2);
        }

        char iname[20];
        size_t max_iname = (insp_w < 180) ? 14U : sizeof(iname);
        (void)user_strcpy_bounded(iname, sel_ent->name, max_iname);
        gfx_draw_text(s, insp_x + 50, body_y + 32, iname, white, pane_bg, false, 1);

        char meta[24];
        char num[12];
        size_t max_meta = (insp_w > 66) ? (size_t)((insp_w - 58) / 8) + 1U : 14U;
        if (max_meta > sizeof(meta)) {
            max_meta = sizeof(meta);
        }
        (void)user_strcpy_bounded(meta, "ID ", sizeof(meta));
        desktop_u64_to_dec(sel_ent->inode_id, num, sizeof(num)); desktop_str_append(meta, sizeof(meta), num);
        if (sel_ent->node_type != DOS_USER_NODE_DIR) {
            desktop_str_append(meta, sizeof(meta), " | ");
            char sbuf[12];
            desktop_format_size_short(sel_ent->size_bytes, sbuf, sizeof(sbuf));
            desktop_str_append(meta, sizeof(meta), sbuf);
        }
        meta[max_meta - 1U] = '\0';
        gfx_draw_text(s, insp_x + 50, body_y + 46, meta, cyan, pane_bg, false, 1);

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

        const char *act_label = (sel_ent->node_type == DOS_USER_NODE_DIR) ? "Open Folder"
                              : (desktop_str_ends_with(sel_ent->name, ".elf") ? "Run Program" : "Edit File");
        int32_t ab_x = insp_x + 12;
        int32_t ab_y = body_y + body_h - 34;
        int32_t ab_w = insp_w - 24;
        gfx_fill_rect(s, ab_x, ab_y, ab_w, 26, gfx_rgb(s, 22U, 101U, 52U));
        gfx_draw_rect(s, ab_x, ab_y, ab_w, 26, green);
        gfx_draw_text(s, ab_x + ((ab_w - ((int32_t)user_strlen(act_label) * 8)) / 2), ab_y + 9, act_label, white, pane_bg, false, 1);
    }

    int32_t sb_y = body_y + body_h + 4;
    gfx_fill_rect(s, ix, sb_y, iw, 22, bar_bg);
    gfx_draw_rect(s, ix, sb_y, iw, 22, border);
    gfx_draw_text(s, ix + 8, sb_y + 7, st->exp_status, gold, bar_bg, false, 1);
}
