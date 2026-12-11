#include "DosGfx.h"
#include "DosFont8x8.h"

/* Cached RAM Backbuffer Eliminates Slow Uncached VRAM Reads And Flicker. */
static uint32_t g_dos_gfx_backbuffer[DOS_GFX_MAX_BACKBUFFER_PIXELS];

bool gfx_initialize(DosGfxSurface *surface) {
    if (surface == NULL) {
        return false;
    }
    user_memzero(surface, sizeof(*surface));
    if (dos_gfx_map(&surface->fb) != SYSCALL_OK ||
        surface->fb.available == 0U ||
        surface->fb.mapped_address == 0ULL ||
        surface->fb.bpp != 32U) {
        return false;
    }
    surface->pixels = (volatile uint32_t *)(uintptr_t)surface->fb.mapped_address;
    surface->pitch_pixels = (uint32_t)(surface->fb.pitch / 4ULL);
    if (surface->fb.width > 0ULL &&
        surface->fb.height > 0ULL &&
        surface->fb.width <= 1920ULL &&
        surface->fb.height <= 1080ULL &&
        (surface->fb.width * surface->fb.height) <= (uint64_t)DOS_GFX_MAX_BACKBUFFER_PIXELS) {
        surface->backbuffer = g_dos_gfx_backbuffer;
        surface->backbuffer_stride = (uint32_t)surface->fb.width;
    }
    return true;
}

uint32_t gfx_rgb(const DosGfxSurface *surface, uint8_t r, uint8_t g, uint8_t b) {
    if (surface == NULL) {
        return ((uint32_t)r << 16U) | ((uint32_t)g << 8U) | (uint32_t)b;
    }
    return ((uint32_t)r << surface->fb.red_shift) |
           ((uint32_t)g << surface->fb.green_shift) |
           ((uint32_t)b << surface->fb.blue_shift);
}

void gfx_put_pixel(DosGfxSurface *surface, int32_t x, int32_t y, uint32_t color) {
    if (surface == NULL || surface->pixels == NULL || x < 0 || y < 0) {
        return;
    }
    if ((uint64_t)x >= surface->fb.width || (uint64_t)y >= surface->fb.height) {
        return;
    }
    if (surface->backbuffer != NULL) {
        surface->backbuffer[((uint32_t)y * surface->backbuffer_stride) + (uint32_t)x] = color;
        return;
    }
    surface->pixels[((uint32_t)y * surface->pitch_pixels) + (uint32_t)x] = color;
}

uint32_t gfx_get_pixel(const DosGfxSurface *surface, int32_t x, int32_t y) {
    if (surface == NULL || surface->pixels == NULL || x < 0 || y < 0) {
        return 0U;
    }
    if ((uint64_t)x >= surface->fb.width || (uint64_t)y >= surface->fb.height) {
        return 0U;
    }
    if (surface->backbuffer != NULL) {
        return surface->backbuffer[((uint32_t)y * surface->backbuffer_stride) + (uint32_t)x];
    }
    return surface->pixels[((uint32_t)y * surface->pitch_pixels) + (uint32_t)x];
}

void gfx_fill_rect(DosGfxSurface *surface, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    if (surface == NULL || surface->pixels == NULL || w <= 0 || h <= 0) {
        return;
    }
    int32_t x0 = (x < 0) ? 0 : x;
    int32_t y0 = (y < 0) ? 0 : y;
    int32_t x1 = x + w;
    int32_t y1 = y + h;
    int32_t max_w = (int32_t)surface->fb.width;
    int32_t max_h = (int32_t)surface->fb.height;
    if (x1 > max_w) {
        x1 = max_w;
    }
    if (y1 > max_h) {
        y1 = max_h;
    }
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    if (surface->backbuffer != NULL) {
        for (int32_t py = y0; py < y1; py++) {
            uint32_t *row = &surface->backbuffer[(uint32_t)py * surface->backbuffer_stride];
            for (int32_t px = x0; px < x1; px++) {
                row[px] = color;
            }
        }
        return;
    }

    for (int32_t py = y0; py < y1; py++) {
        volatile uint32_t *row = &surface->pixels[(uint32_t)py * surface->pitch_pixels];
        for (int32_t px = x0; px < x1; px++) {
            row[px] = color;
        }
    }
}

void gfx_present_rect(const DosGfxSurface *surface, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (surface == NULL || surface->pixels == NULL || surface->backbuffer == NULL || w <= 0 || h <= 0) {
        return;
    }
    int32_t max_w = (int32_t)surface->fb.width;
    int32_t max_h = (int32_t)surface->fb.height;
    int32_t x0 = (x < 0) ? 0 : x;
    int32_t y0 = (y < 0) ? 0 : y;
    int32_t x1 = ((x + w) > max_w) ? max_w : (x + w);
    int32_t y1 = ((y + h) > max_h) ? max_h : (y + h);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    int32_t count = x1 - x0;
    for (int32_t py = y0; py < y1; py++) {
        uint64_t row_off = ((uint64_t)(uint32_t)py * surface->pitch_pixels) + (uint64_t)(uint32_t)x0;
        const uint32_t *src = &surface->backbuffer[((uint32_t)py * surface->backbuffer_stride) + (uint32_t)x0];
        volatile uint32_t *dst = &surface->pixels[row_off];
        uint64_t vram_addr = surface->fb.mapped_address + (row_off * 4ULL);
        int32_t px = 0;

        /* Align VRAM Pointer To 8 Bytes Before Issuing Sequential 64-Bit Stores. */
        if ((vram_addr & 7ULL) != 0ULL && px < count) {
            dst[px] = src[px];
            px++;
            vram_addr += 4ULL;
        }
        while ((px + 1) < count) {
            uint64_t packed = (uint64_t)src[px] | ((uint64_t)src[px + 1] << 32U);
            *(volatile uint64_t *)(uintptr_t)vram_addr = packed;
            px += 2;
            vram_addr += 8ULL;
        }
        if (px < count) {
            dst[px] = src[px];
        }
    }
}

void gfx_present_full(const DosGfxSurface *surface) {
    if (surface == NULL) {
        return;
    }
    gfx_present_rect(surface, 0, 0, (int32_t)surface->fb.width, (int32_t)surface->fb.height);
}

void gfx_draw_rect(DosGfxSurface *surface, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    if (w <= 0 || h <= 0) {
        return;
    }
    gfx_fill_rect(surface, x, y, w, 1, color);
    gfx_fill_rect(surface, x, y + h - 1, w, 1, color);
    gfx_fill_rect(surface, x, y, 1, h, color);
    gfx_fill_rect(surface, x + w - 1, y, 1, h, color);
}

void gfx_draw_line(DosGfxSurface *surface, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color) {
    int32_t dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
    int32_t sx = (x0 < x1) ? 1 : -1;
    int32_t dy = -((y1 >= y0) ? (y1 - y0) : (y0 - y1));
    int32_t sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;

    for (;;) {
        gfx_put_pixel(surface, x0, y0, color);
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

void gfx_draw_circle(DosGfxSurface *surface, int32_t cx, int32_t cy, int32_t radius, uint32_t color) {
    if (radius <= 0) {
        gfx_put_pixel(surface, cx, cy, color);
        return;
    }
    int32_t x = radius;
    int32_t y = 0;
    int32_t err = 1 - x;

    while (x >= y) {
        gfx_put_pixel(surface, cx + x, cy + y, color);
        gfx_put_pixel(surface, cx + y, cy + x, color);
        gfx_put_pixel(surface, cx - y, cy + x, color);
        gfx_put_pixel(surface, cx - x, cy + y, color);
        gfx_put_pixel(surface, cx - x, cy - y, color);
        gfx_put_pixel(surface, cx - y, cy - x, color);
        gfx_put_pixel(surface, cx + y, cy - x, color);
        gfx_put_pixel(surface, cx + x, cy - y, color);
        y++;
        if (err < 0) {
            err += (2 * y) + 1;
        } else {
            x--;
            err += 2 * (y - x + 1);
        }
    }
}

void gfx_draw_char(DosGfxSurface *surface,
                   int32_t x,
                   int32_t y,
                   char ch,
                   uint32_t fg_color,
                   uint32_t bg_color,
                   bool opaque_bg,
                   int32_t scale) {
    uint8_t code = (uint8_t)ch;
    if (code < 0x20U || code > 0x7EU) {
        code = (uint8_t)' ';
    }
    if (scale < 1) {
        scale = 1;
    }
    const uint8_t *glyph = DOS_FONT_8X8[code - 0x20U];
    for (int32_t row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int32_t col = 0; col < 8; col++) {
            bool on = (bits & (0x80U >> (uint32_t)col)) != 0U;
            if (on || opaque_bg) {
                uint32_t c = on ? fg_color : bg_color;
                if (scale == 1) {
                    gfx_put_pixel(surface, x + col, y + row, c);
                } else {
                    gfx_fill_rect(surface, x + (col * scale), y + (row * scale), scale, scale, c);
                }
            }
        }
    }
}

void gfx_draw_text(DosGfxSurface *surface,
                   int32_t x,
                   int32_t y,
                   const char *text,
                   uint32_t fg_color,
                   uint32_t bg_color,
                   bool opaque_bg,
                   int32_t scale) {
    if (text == NULL) {
        return;
    }
    if (scale < 1) {
        scale = 1;
    }
    int32_t step = 8 * scale;
    int32_t cursor_x = x;
    for (size_t i = 0U; text[i] != '\0'; i++) {
        gfx_draw_char(surface, cursor_x, y, text[i], fg_color, bg_color, opaque_bg, scale);
        cursor_x += step;
    }
}
