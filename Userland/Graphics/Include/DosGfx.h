#ifndef DOS_USER_GFX_H
#define DOS_USER_GFX_H

#include "DosUserRuntime.h"

#include <stdbool.h>
#include <stdint.h>

#define DOS_GFX_MAX_BACKBUFFER_PIXELS (1920U * 1080U)

typedef struct DosGfxSurface {
    DosFramebufferInfo fb;
    volatile uint32_t *pixels;
    uint32_t pitch_pixels;
    uint32_t *backbuffer;
    uint32_t backbuffer_stride;
} DosGfxSurface;

bool gfx_initialize(DosGfxSurface *surface);
uint32_t gfx_rgb(const DosGfxSurface *surface, uint8_t r, uint8_t g, uint8_t b);
void gfx_put_pixel(DosGfxSurface *surface, int32_t x, int32_t y, uint32_t color);
uint32_t gfx_get_pixel(const DosGfxSurface *surface, int32_t x, int32_t y);
void gfx_fill_rect(DosGfxSurface *surface, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
void gfx_present_rect(const DosGfxSurface *surface, int32_t x, int32_t y, int32_t w, int32_t h);
void gfx_present_full(const DosGfxSurface *surface);
void gfx_draw_rect(DosGfxSurface *surface, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
void gfx_draw_line(DosGfxSurface *surface, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);
void gfx_draw_circle(DosGfxSurface *surface, int32_t cx, int32_t cy, int32_t radius, uint32_t color);
void gfx_draw_char(DosGfxSurface *surface,
                   int32_t x,
                   int32_t y,
                   char ch,
                   uint32_t fg_color,
                   uint32_t bg_color,
                   bool opaque_bg,
                   int32_t scale);
void gfx_draw_text(DosGfxSurface *surface,
                   int32_t x,
                   int32_t y,
                   const char *text,
                   uint32_t fg_color,
                   uint32_t bg_color,
                   bool opaque_bg,
                   int32_t scale);

#endif
