#include "BootConsole.h"
#include "ConsoleFont8x8.h"
#include "FreestandingRuntime.h"

#include <stddef.h>
#include <stdint.h>

#define BOOT_CONSOLE_MARGIN_X   20U
#define BOOT_CONSOLE_TOP_Y      38U
#define BOOT_CONSOLE_CHAR_W     8U
#define BOOT_CONSOLE_LINE_H     10U

static volatile uint32_t *g_con_pixels = NULL;
static uint32_t g_con_width = 0U;
static uint32_t g_con_height = 0U;
static uint32_t g_con_pitch_pixels = 0U;
static uint8_t g_red_shift = 16U;
static uint8_t g_green_shift = 8U;
static uint8_t g_blue_shift = 0U;

static uint32_t g_cols = 0U;
static uint32_t g_rows = 0U;
static uint32_t g_cur_col = 0U;
static uint32_t g_cur_row = 0U;
static uint32_t g_bg_color = 0U;
static uint32_t g_fg_color = 0U;
static uint32_t g_hdr_color = 0U;
static bool g_con_enabled = false;
static char g_line_prefix[16];
static size_t g_line_pos = 0U;

static uint32_t pack_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint32_t)r << g_red_shift) |
           ((uint32_t)g << g_green_shift) |
           ((uint32_t)b << g_blue_shift);
}

static void fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color) {
    if (g_con_pixels == NULL || x >= g_con_width || y >= g_con_height) {
        return;
    }
    uint32_t x1 = (x + w > g_con_width) ? g_con_width : (x + w);
    uint32_t y1 = (y + h > g_con_height) ? g_con_height : (y + h);
    for (uint32_t py = y; py < y1; py++) {
        volatile uint32_t *row = &g_con_pixels[py * g_con_pitch_pixels];
        for (uint32_t px = x; px < x1; px++) {
            row[px] = color;
        }
    }
}

static void draw_char_at(uint32_t col, uint32_t row, char ch, uint32_t fg, uint32_t bg) {
    uint8_t code = (uint8_t)ch;
    if (code < 0x20U || code > 0x7EU) {
        code = (uint8_t)' ';
    }
    const uint8_t *glyph = KERNEL_FONT_8X8[code - 0x20U];
    uint32_t px = BOOT_CONSOLE_MARGIN_X + (col * BOOT_CONSOLE_CHAR_W);
    uint32_t py = BOOT_CONSOLE_TOP_Y + (row * BOOT_CONSOLE_LINE_H);

    for (uint32_t r = 0U; r < 8U; r++) {
        uint8_t bits = glyph[r];
        volatile uint32_t *dst = &g_con_pixels[((py + r) * g_con_pitch_pixels) + px];
        for (uint32_t c = 0U; c < 8U; c++) {
            dst[c] = ((bits & (0x80U >> c)) != 0U) ? fg : bg;
        }
    }
}

static void scroll_up_one_line(void) {
    uint32_t top = BOOT_CONSOLE_TOP_Y;
    uint32_t visible_h = g_rows * BOOT_CONSOLE_LINE_H;
    for (uint32_t py = top; (py + BOOT_CONSOLE_LINE_H) < (top + visible_h); py++) {
        uint32_t *dst = (uint32_t *)(void *)&g_con_pixels[py * g_con_pitch_pixels];
        const uint32_t *src = (const uint32_t *)(const void *)&g_con_pixels[(py + BOOT_CONSOLE_LINE_H) * g_con_pitch_pixels];
        memcpy(dst, src, (size_t)g_con_width * sizeof(uint32_t));
    }
    fill_rect(0U, top + ((g_rows - 1U) * BOOT_CONSOLE_LINE_H), g_con_width, BOOT_CONSOLE_LINE_H, g_bg_color);
}

static void draw_header_bar(void) {
    const char *title = "DURGONIX OPERATING SYSTEM V1  |  UEFI KERNEL BOOT LOG (ACPI/PMM/VMM/SCHED/NET/DFS/RING3)";
    uint32_t bar_bg = pack_rgb(18U, 34U, 56U);
    uint32_t line_fg = pack_rgb(76U, 152U, 224U);
    fill_rect(0U, 0U, g_con_width, BOOT_CONSOLE_TOP_Y - 6U, bar_bg);
    fill_rect(0U, BOOT_CONSOLE_TOP_Y - 6U, g_con_width, 2U, line_fg);
    for (size_t i = 0U; title[i] != '\0' && i < g_cols; i++) {
        uint8_t code = (uint8_t)title[i];
        const uint8_t *glyph = KERNEL_FONT_8X8[(code >= 0x20U && code <= 0x7EU) ? (code - 0x20U) : 0U];
        uint32_t px = BOOT_CONSOLE_MARGIN_X + ((uint32_t)i * BOOT_CONSOLE_CHAR_W);
        for (uint32_t r = 0U; r < 8U; r++) {
            uint8_t bits = glyph[r];
            volatile uint32_t *dst = &g_con_pixels[((12U + r) * g_con_pitch_pixels) + px];
            for (uint32_t c = 0U; c < 8U; c++) {
                dst[c] = ((bits & (0x80U >> c)) != 0U) ? g_hdr_color : bar_bg;
            }
        }
    }
}

void boot_console_init(const BootInformation *boot_info) {
    g_con_enabled = false;
    if (boot_info == NULL || !boot_info->has_framebuffer ||
        boot_info->framebuffer_address == 0ULL || boot_info->framebuffer_bpp != 32U ||
        boot_info->framebuffer_width < 640ULL || boot_info->framebuffer_height < 480ULL) {
        return;
    }

    g_con_pixels = (volatile uint32_t *)(uintptr_t)boot_info->framebuffer_address;
    g_con_width = (uint32_t)boot_info->framebuffer_width;
    g_con_height = (uint32_t)boot_info->framebuffer_height;
    g_con_pitch_pixels = (uint32_t)(boot_info->framebuffer_pitch / 4ULL);
    g_red_shift = boot_info->framebuffer_red_shift;
    g_green_shift = boot_info->framebuffer_green_shift;
    g_blue_shift = boot_info->framebuffer_blue_shift;

    g_bg_color = pack_rgb(10U, 14U, 20U);
    g_fg_color = pack_rgb(206U, 220U, 236U);
    g_hdr_color = pack_rgb(120U, 215U, 255U);

    g_cols = (g_con_width - (2U * BOOT_CONSOLE_MARGIN_X)) / BOOT_CONSOLE_CHAR_W;
    g_rows = (g_con_height - BOOT_CONSOLE_TOP_Y - 12U) / BOOT_CONSOLE_LINE_H;
    if (g_cols < 40U || g_rows < 16U) {
        return;
    }

    g_cur_col = 0U;
    g_cur_row = 0U;
    g_line_pos = 0U;
    memzero(g_line_prefix, sizeof(g_line_prefix));

    fill_rect(0U, 0U, g_con_width, g_con_height, g_bg_color);
    draw_header_bar();
    g_con_enabled = true;
}

void boot_console_set_enabled(bool enabled) {
    if (g_con_pixels == NULL) {
        g_con_enabled = false;
        return;
    }
    g_con_enabled = enabled;
}

void boot_console_write_char(char ch) {
    if (!g_con_enabled || g_con_pixels == NULL) {
        return;
    }

    if (ch == '\r') {
        g_cur_col = 0U;
        return;
    }

    if (ch == '\n') {
        g_cur_col = 0U;
        g_cur_row++;
        if (g_cur_row >= g_rows) {
            scroll_up_one_line();
            g_cur_row = g_rows - 1U;
        }
        g_line_pos = 0U;
        memzero(g_line_prefix, sizeof(g_line_prefix));
        return;
    }

    if (g_line_pos + 1U < sizeof(g_line_prefix)) {
        g_line_prefix[g_line_pos++] = ch;
        g_line_prefix[g_line_pos] = '\0';
    }

    uint32_t fg = g_fg_color;
    if (cstr_compare_n(g_line_prefix, "[DOS EXCEPTION]", 15U) == 0 ||
        cstr_compare_n(g_line_prefix, "[DOS PANIC]", 11U) == 0) {
        fg = pack_rgb(255U, 100U, 100U);
    } else if (cstr_compare_n(g_line_prefix, "[DOS", 4U) == 0) {
        fg = pack_rgb(112U, 232U, 160U);
    }

    draw_char_at(g_cur_col, g_cur_row, ch, fg, g_bg_color);
    g_cur_col++;
    if (g_cur_col >= g_cols) {
        g_cur_col = 0U;
        g_cur_row++;
        if (g_cur_row >= g_rows) {
            scroll_up_one_line();
            g_cur_row = g_rows - 1U;
        }
    }
}
