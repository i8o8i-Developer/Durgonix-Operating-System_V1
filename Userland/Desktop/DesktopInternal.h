#ifndef DOS_USER_DESKTOP_INTERNAL_H
#define DOS_USER_DESKTOP_INTERNAL_H

#include "DosFont8x8.h"
#include "DosGfx.h"
#include "DosUserRuntime.h"

#define WM_WINDOW_COUNT     6U
#define WM_TITLEBAR_HEIGHT  28
#define TOP_BAR_HEIGHT      34
#define DOCK_BAR_HEIGHT     48
#define DOCK_ITEM_COUNT     6U
#define DESKTOP_ICON_COUNT  6U

#define TERM_ROWS           48U
#define TERM_COLS           84U
#define TERM_INPUT_MAX      110U
#define TERM_CWD_MAX        128U
#define CURSOR_W            12
#define CURSOR_H            16

#define EDITOR_BUF_MAX      2048U
#define SYSMON_HISTORY_LEN  32U
#define EXP_MAX_ENTRIES     24U
#define EXP_HIST_MAX        8U
#define EXP_PREVIEW_MAX     220U

#define WM_RESIZE_NONE      0U
#define WM_RESIZE_RIGHT     1U
#define WM_RESIZE_BOTTOM    2U
#define WM_RESIZE_CORNER    (WM_RESIZE_RIGHT | WM_RESIZE_BOTTOM)

#define ANIM_STAGE_W        460
#define ANIM_STAGE_H        280

#define TOP_BTN_W_LOGOUT    68
#define TOP_BTN_W_REBOOT    68
#define TOP_BTN_W_POWER     84
#define TOP_BTN_POWER_X(w)  ((w) - 92)
#define TOP_BTN_REBOOT_X(w) ((w) - 166)
#define TOP_BTN_LOGOUT_X(w) ((w) - 240)

typedef struct WmWindow {
    uint32_t id;
    const char *title;
    bool open;
    bool maximized;
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
    int32_t min_w;
    int32_t min_h;
    int32_t restore_x;
    int32_t restore_y;
    int32_t restore_w;
    int32_t restore_h;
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
    int32_t resizing_window;
    uint32_t resize_edges;
    int32_t resize_start_x;
    int32_t resize_start_y;
    int32_t resize_orig_w;
    int32_t resize_orig_h;
    int32_t title_last_win;
    uint64_t title_last_click_ms;

    /* Built-In Graphical Terminal State. */
    char term_cwd[TERM_CWD_MAX];
    char term_lines[TERM_ROWS][TERM_COLS + 1U];
    uint32_t term_count;
    char term_input[TERM_INPUT_MAX];
    size_t term_input_len;

    /* Live Hardware Telemetry & History For System Monitor. */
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
    uint32_t file_create_seq;
    uint32_t dir_create_seq;

    /* Network Center Diagnostic Status. */
    char net_status_line[72];

    /* Built-In Text Editor Application State. */
    char editor_path[TERM_CWD_MAX];
    char editor_buf[EDITOR_BUF_MAX];
    size_t editor_len;
    bool editor_dirty;
    char editor_status[64];
    uint32_t editor_new_seq;

    /* Built-In Programmer Calculator State. */
    char calc_display[28];
    char calc_expr[40];
    int64_t calc_accum;
    char calc_op;
    bool calc_fresh;
    bool calc_error;

    /* Session Authentication & Cached Clock State. */
    char logged_in_user[24];
    char cached_rtc[24];
    uint64_t cached_rtc_ms;

    uint32_t routed_events;
    uint32_t terminal_commands;
} DesktopState;

/* Shared Utility Helpers (WindowManager.c). */
void desktop_u64_to_dec(uint64_t val, char *buf, size_t cap);
void desktop_u64_to_dec2(uint64_t val, char *buf, size_t cap);
void desktop_u8_to_hex2(uint8_t val, char *buf, size_t cap);
void desktop_i64_to_dec(int64_t val, char *buf, size_t cap);
void desktop_str_append(char *dst, size_t cap, const char *src);
bool desktop_str_ends_with(const char *str, const char *suffix);
void desktop_format_size_short(uint32_t bytes, char *buf, size_t cap);
void desktop_ipv4_to_str(uint32_t ip, char *buf, size_t cap);
void desktop_mac_to_str(const uint8_t mac[6], char *buf, size_t cap);
bool desktop_point_in_rect(int32_t px, int32_t py, int32_t rx, int32_t ry, int32_t rw, int32_t rh);
void desktop_resolve_vfs_path(const char *cwd, const char *input, char *out, size_t cap);

/* Window Manager & Icons (WindowManager.c). */
void wm_cursor_restore(DesktopState *st);
void wm_cursor_draw(DesktopState *st);
void wm_move_cursor(DesktopState *st, int32_t new_x, int32_t new_y);
void wm_draw_folder_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale);
void wm_draw_elf_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale);
void wm_draw_doc_icon(DosGfxSurface *s, int32_t x, int32_t y, int32_t scale);
void wm_refresh_rtc_cache(DesktopState *st, bool force);
void wm_render_desktop_dirty(DesktopState *st, int32_t rx, int32_t ry, int32_t rw, int32_t rh);
void wm_render_desktop_full(DesktopState *st);
void wm_bring_to_front(DesktopState *st, uint32_t win_idx);
void wm_toggle_maximize(DesktopState *st, uint32_t win_idx);
bool wm_verify_rendered_pixels(const DesktopState *st);
bool wm_poll_coalesced_event(DesktopState *st,
                             DosInputEvent *out_ev,
                             uint64_t timeout_ms,
                             DosInputEvent *pending_ev,
                             bool *has_pending);

/* Terminal Application (TerminalApp.c). */
void term_push_line(DesktopState *st, const char *text);
void term_push_multiline(DesktopState *st, const char *text);
void term_exec_command(DesktopState *st, bool *out_logout, bool *out_internal_shell_exit);
void draw_terminal_interior(DesktopState *st);

typedef struct ExplorerLayout {
    int32_t ix;
    int32_t iy;
    int32_t iw;
    int32_t tb_y;
    int32_t body_y;
    int32_t body_h;
    int32_t side_w;
    int32_t insp_w;
    int32_t list_x;
    int32_t list_w;
    int32_t insp_x;
} ExplorerLayout;

/* File Explorer Application (FileExplorerApp.c). */
void explorer_compute_layout(const WmWindow *win, ExplorerLayout *out);
void explorer_refresh_selection_preview(DesktopState *st);
void explorer_navigate(DesktopState *st, const char *path, bool record_hist);
void explorer_open_selected(DesktopState *st);
void explorer_create_new_file(DesktopState *st);
void explorer_create_new_dir(DesktopState *st);
void explorer_delete_selected(DesktopState *st);
void draw_files_interior(DesktopState *st);

/* System Monitor & Network Center Applications (SysMonitorApp.c). */
void sysmon_sample(DesktopState *st, bool force);
void draw_sysmon_interior(DesktopState *st);
void draw_network_interior(DesktopState *st);

/* Text Editor Application (TextEditorApp.c). */
void editor_init_default(DesktopState *st);
void editor_open_file(DesktopState *st, const char *path);
void editor_save_file(DesktopState *st);
void editor_handle_click(DesktopState *st, int32_t ex, int32_t ey);
void editor_handle_key(DesktopState *st, uint8_t ascii);
void draw_editor_interior(DesktopState *st);

/* Programmer Calculator Application (CalculatorApp.c). */
void calc_init(DesktopState *st);
void calc_handle_click(DesktopState *st, int32_t ex, int32_t ey);
void calc_handle_key(DesktopState *st, uint8_t ascii);
void draw_calculator_interior(DesktopState *st);

/* Boot Animation & Login Screen (LoginScreen.c). */
void play_boot_animation(DesktopState *st);
void play_login_screen(DesktopState *st);

#endif
