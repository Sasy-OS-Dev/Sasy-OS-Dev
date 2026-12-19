#ifndef SASY_GFX_H
#define SASY_GFX_H

#include <stdint.h>
#include "uefi.h"
#include "font.h"

#define CURSOR_ARROW 0
#define CURSOR_IBEAM 1
#define CURSOR_HAND  2

#define CURSOR_W 16
#define CURSOR_H 22

typedef struct {
    volatile uint32_t *fb;
    uint32_t *back;
    uint32_t *bg;
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint32_t bpp;
    EFI_GRAPHICS_PIXEL_FORMAT format;
    uint8_t r_shift, g_shift, b_shift;
    uint8_t r_bits,  g_bits,  b_bits;
} gfx_t;

static gfx_t G;

/* Mouse overlay tracking (G.back never contains the cursor!) */
static int cursor_enabled = 0;
static int cursor_drawn = 0;
static int cursor_x = 0;
static int cursor_y = 0;
static int cursor_shape = CURSOR_ARROW;
static uint32_t cursor_accent = 0x38BDF8;
static int in_cursor_blit = 0;

static void mask_info(uint32_t mask, uint8_t *shift, uint8_t *bits) {
    uint8_t s = 0, b = 0;
    if (mask == 0) { *shift = 0; *bits = 0; return; }
    while (!(mask & 1U)) { mask >>= 1; s++; }
    while (mask & 1U)    { mask >>= 1; b++; }
    *shift = s;
    *bits  = b;
}

static inline uint32_t pack_pixel(uint32_t rgb) {
    if (G.format == PixelBlueGreenRedReserved8BitPerColor) return rgb;
    uint32_t r = (rgb >> 16) & 0xFF;
    uint32_t g = (rgb >> 8)  & 0xFF;
    uint32_t b =  rgb        & 0xFF;
    if (G.format == PixelRedGreenBlueReserved8BitPerColor) {
        return (b << 16) | (g << 8) | r;
    }
    uint32_t rv = (G.r_bits < 8) ? (r >> (8 - G.r_bits)) : r;
    uint32_t gv = (G.g_bits < 8) ? (g >> (8 - G.g_bits)) : g;
    uint32_t bv = (G.b_bits < 8) ? (b >> (8 - G.b_bits)) : b;
    return (rv << G.r_shift) | (gv << G.g_shift) | (bv << G.b_shift);
}

static inline uint32_t lerp_rgb(uint32_t c0, uint32_t c1, uint32_t t255) {
    uint32_t inv = 255U - t255;
    uint32_t r = ((((c0 >> 16) & 0xFF) * inv) + (((c1 >> 16) & 0xFF) * t255)) / 255U;
    uint32_t g = ((((c0 >> 8)  & 0xFF) * inv) + (((c1 >> 8)  & 0xFF) * t255)) / 255U;
    uint32_t b = ((( c0        & 0xFF) * inv) + (( c1        & 0xFF) * t255)) / 255U;
    return (r << 16) | (g << 8) | b;
}

static inline uint32_t blend_pixel(uint32_t dst, uint32_t src, uint32_t alpha) {
    if (alpha >= 255U) return src;
    if (alpha == 0U)   return dst;
    return lerp_rgb(dst, src, alpha);
}

/* Crisp modern arrow sprite ('.' empty, 's' shadow, 'o' dark outline, 'w' white, 'a' accent) */
static const char cursor_arrow_spr[20][15] = {
    "o.............",
    "oo............",
    "owo...........",
    "owwo..........",
    "owwwo.........",
    "owwwwo........",
    "owwwwwo.......",
    "owwwwwwo......",
    "owwwwwwwo.....",
    "owwwwwwwwo....",
    "owwwwwwwwwo...",
    "owwwwwaaaaao..",
    "owwwowooooo...",
    "oww.owo.......",
    "ow..owo.......",
    "o....owo......",
    ".....owo......",
    "......owo.....",
    "......ooo.....",
    ".............."
};

/* Crisp modern I-Beam text selection cursor (hotspot shifted -4,-9) */
static const char cursor_ibeam_spr[20][11] = {
    "oowoo..ooo",
    ".ooo...ooo",
    "...owwo...",
    "....oo....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....ow....",
    "....oo....",
    "...owwo...",
    ".ooo...ooo",
    "oowoo..ooo",
    ".........."
};

static void cursor_bounds(int x, int y, int shape, int *bx, int *by) {
    if (shape == CURSOR_IBEAM) {
        *bx = x - 4;
        *by = y - 9;
    } else {
        *bx = x;
        *by = y;
    }
}

static void draw_cursor_to_fb(int x, int y, int shape) {
    int bx, by;
    cursor_bounds(x, y, shape, &bx, &by);

    if (shape == CURSOR_IBEAM) {
        for (int r = 0; r < 19; r++) {
            int py = by + r;
            if (py < 0 || py >= (int)G.height) continue;
            for (int c = 0; c < 9; c++) {
                int px = bx + c;
                if (px < 0 || px >= (int)G.width) continue;
                char ch = '.';
                if (r == 0 || r == 18) {
                    if (c == 0 || c == 1 || c == 2 || c == 6 || c == 7 || c == 8) ch = 'o';
                    else if (c == 3 || c == 4 || c == 5) ch = 'w';
                } else if (r == 1 || r == 17) {
                    if (c == 2 || c == 3 || c == 5 || c == 6) ch = 'o';
                    else if (c == 4) ch = 'w';
                } else {
                    if (c == 3 || c == 5) ch = 'o';
                    else if (c == 4) ch = 'w';
                }
                if (ch == '.') continue;
                uint32_t bg = G.back[(uint32_t)py * G.width + (uint32_t)px];
                uint32_t col = (ch == 'w') ? 0xFFFFFF : blend_pixel(bg, 0x050914, 210);
                G.fb[(uint32_t)py * G.pitch + (uint32_t)px] = pack_pixel(col);
            }
        }
        (void)cursor_ibeam_spr;
        return;
    }

    /* Arrow (and Hand-tinted accent arrow) with soft drop shadow */
    for (int r = 0; r < 19; r++) {
        for (int c = 0; c < 13; c++) {
            char ch = cursor_arrow_spr[r][c];
            if (ch == '.') continue;

            /* Soft shadow offset (+2, +2) */
            int sx = bx + c + 2, sy = by + r + 2;
            if (sx >= 0 && sy >= 0 && sx < (int)G.width && sy < (int)G.height) {
                char under = (r + 2 < 19 && c + 2 < 13) ? cursor_arrow_spr[r + 2][c + 2] : '.';
                if (under == '.') {
                    uint32_t bg = G.back[(uint32_t)sy * G.width + (uint32_t)sx];
                    G.fb[(uint32_t)sy * G.pitch + (uint32_t)sx] = pack_pixel(blend_pixel(bg, 0x000000, 95));
                }
            }
        }
    }
    for (int r = 0; r < 19; r++) {
        int py = by + r;
        if (py < 0 || py >= (int)G.height) continue;
        for (int c = 0; c < 13; c++) {
            char ch = cursor_arrow_spr[r][c];
            if (ch == '.') continue;
            int px = bx + c;
            if (px < 0 || px >= (int)G.width) continue;
            uint32_t col;
            if (ch == 'o') col = 0x070B16;
            else if (ch == 'a') col = cursor_accent;
            else col = (shape == CURSOR_HAND) ? lerp_rgb(0xFFFFFF, cursor_accent, 75) : 0xF8FAFC;
            G.fb[(uint32_t)py * G.pitch + (uint32_t)px] = pack_pixel(col);
        }
    }
}

static void gfx_blit_rect(int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)G.width)  w = (int)G.width  - x;
    if (y + h > (int)G.height) h = (int)G.height - y;
    if (w <= 0 || h <= 0) return;

    if (G.format == PixelBlueGreenRedReserved8BitPerColor) {
        for (int row = y; row < y + h; row++) {
            uint32_t *src = G.back + (uint32_t)row * G.width + (uint32_t)x;
            volatile uint32_t *dst = G.fb + (uint32_t)row * G.pitch + (uint32_t)x;
            for (int col = 0; col < w; col++) dst[col] = src[col];
        }
    } else {
        for (int row = y; row < y + h; row++) {
            uint32_t *src = G.back + (uint32_t)row * G.width + (uint32_t)x;
            volatile uint32_t *dst = G.fb + (uint32_t)row * G.pitch + (uint32_t)x;
            for (int col = 0; col < w; col++) dst[col] = pack_pixel(src[col]);
        }
    }

    if (!in_cursor_blit && cursor_enabled && cursor_drawn) {
        int bx, by;
        cursor_bounds(cursor_x, cursor_y, cursor_shape, &bx, &by);
        if (x < bx + CURSOR_W && x + w > bx && y < by + CURSOR_H && y + h > by) {
            in_cursor_blit = 1;
            draw_cursor_to_fb(cursor_x, cursor_y, cursor_shape);
            in_cursor_blit = 0;
        }
    }
}

static void gfx_cursor_update(int new_x, int new_y, int new_shape) {
    if (!cursor_enabled) return;
    in_cursor_blit = 1;
    if (cursor_drawn) {
        int obx, oby;
        cursor_bounds(cursor_x, cursor_y, cursor_shape, &obx, &oby);
        gfx_blit_rect(obx, oby, CURSOR_W, CURSOR_H);
    }
    cursor_x = new_x;
    cursor_y = new_y;
    cursor_shape = new_shape;
    cursor_drawn = 1;
    draw_cursor_to_fb(cursor_x, cursor_y, cursor_shape);
    in_cursor_blit = 0;
}

static void gfx_blit_all(void) {
    gfx_blit_rect(0, 0, (int)G.width, (int)G.height);
}

static void gfx_put_alpha(uint32_t *buf, int x, int y, uint32_t rgb, uint32_t alpha) {
    if (x < 0 || y < 0 || x >= (int)G.width || y >= (int)G.height) return;
    uint32_t idx = (uint32_t)y * G.width + (uint32_t)x;
    buf[idx] = blend_pixel(buf[idx], rgb, alpha);
}

static void gfx_fill_rect(uint32_t *buf, int x, int y, int w, int h, uint32_t rgb, uint32_t alpha) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)G.width)  w = (int)G.width  - x;
    if (y + h > (int)G.height) h = (int)G.height - y;
    if (w <= 0 || h <= 0) return;

    for (int row = y; row < y + h; row++) {
        uint32_t *p = buf + (uint32_t)row * G.width + (uint32_t)x;
        if (alpha >= 255U) {
            for (int col = 0; col < w; col++) p[col] = rgb;
        } else {
            for (int col = 0; col < w; col++) p[col] = blend_pixel(p[col], rgb, alpha);
        }
    }
}

static void gfx_restore_rect(int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)G.width)  w = (int)G.width  - x;
    if (y + h > (int)G.height) h = (int)G.height - y;
    if (w <= 0 || h <= 0) return;

    for (int row = y; row < y + h; row++) {
        uint32_t off = (uint32_t)row * G.width + (uint32_t)x;
        uint32_t *dst = G.back + off;
        uint32_t *src = G.bg + off;
        for (int col = 0; col < w; col++) dst[col] = src[col];
    }
}

static uint32_t isqrt32(uint32_t n) {
    uint32_t x = n, y = (x + 1) >> 1;
    if (n == 0) return 0;
    while (y < x) { x = y; y = (x + n / x) >> 1; }
    return x;
}

static uint32_t rounded_rect_coverage(int px, int py, int x, int y, int w, int h, int r) {
    if (px < x || py < y || px >= x + w || py >= y + h) return 0;
    int cx = -1, cy = -1;
    if (px < x + r) cx = x + r;
    else if (px >= x + w - r) cx = x + w - r - 1;
    if (py < y + r) cy = y + r;
    else if (py >= y + h - r) cy = y + h - r - 1;
    if (cx < 0 || cy < 0) return 255;

    int dx = px - cx, dy = py - cy;
    int d2 = dx * dx + dy * dy;
    int ri = r - 1;
    if (d2 <= ri * ri) return 255;
    if (d2 >= (r + 1) * (r + 1)) return 0;

    uint32_t d4 = isqrt32((uint32_t)d2 * 16U);
    uint32_t r4 = (uint32_t)r * 4U;
    if (d4 >= r4 + 2U) return 0;
    if (d4 + 2U <= r4) return 255;
    return (r4 + 2U - d4) * 63U;
}

static void gfx_fill_rounded_rect(uint32_t *buf, int x, int y, int w, int h, int r,
                                  uint32_t rgb, uint32_t alpha) {
    int y0 = y < 0 ? 0 : y;
    int y1 = (y + h > (int)G.height) ? (int)G.height : y + h;
    int x0 = x < 0 ? 0 : x;
    int x1 = (x + w > (int)G.width) ? (int)G.width : x + w;
    for (int py = y0; py < y1; py++) {
        uint32_t *row = buf + (uint32_t)py * G.width;
        for (int px = x0; px < x1; px++) {
            uint32_t cov = rounded_rect_coverage(px, py, x, y, w, h, r);
            if (cov == 0) continue;
            row[px] = blend_pixel(row[px], rgb, (cov * alpha) / 255U);
        }
    }
}

static void gfx_rounded_border_grad(uint32_t *buf, int x, int y, int w, int h, int r,
                                    uint32_t c_left, uint32_t c_right, uint32_t alpha) {
    int y0 = y < 0 ? 0 : y;
    int y1 = (y + h > (int)G.height) ? (int)G.height : y + h;
    int x0 = x < 0 ? 0 : x;
    int x1 = (x + w > (int)G.width) ? (int)G.width : x + w;
    for (int py = y0; py < y1; py++) {
        uint32_t *row = buf + (uint32_t)py * G.width;
        for (int px = x0; px < x1; px++) {
            uint32_t outer = rounded_rect_coverage(px, py, x, y, w, h, r);
            if (outer == 0) continue;
            uint32_t inner = rounded_rect_coverage(px, py, x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 0);
            if (outer <= inner) continue;
            uint32_t edge = outer - inner;
            uint32_t t = (w > 1) ? (uint32_t)(px - x) * 255U / (uint32_t)(w - 1) : 0;
            uint32_t c = lerp_rgb(c_left, c_right, t);
            row[px] = blend_pixel(row[px], c, (edge * alpha) / 255U);
        }
    }
}

static void gfx_draw_chevron_down(uint32_t *buf, int cx, int cy, uint32_t rgb, uint32_t alpha) {
    for (int i = 0; i < 4; i++) {
        gfx_put_alpha(buf, cx - 3 + i, cy - 1 + i, rgb, alpha);
        gfx_put_alpha(buf, cx + 3 - i, cy - 1 + i, rgb, alpha);
        gfx_put_alpha(buf, cx - 3 + i, cy + i,     rgb, alpha / 2);
        gfx_put_alpha(buf, cx + 3 - i, cy + i,     rgb, alpha / 2);
    }
}

static void gfx_draw_char(uint32_t *buf, int x, int y, char ch, uint32_t fg, int scale) {
    if (ch < 0x20 || ch > 0x7E) return;
    const uint8_t *glyph = sasy_font5x7[(int)ch - 0x20];
    for (int row = 0; row < 7; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 5; col++) {
            if (bits & (0x10U >> col)) {
                gfx_fill_rect(buf, x + col * scale, y + row * scale, scale, scale, fg, 255);
            }
        }
    }
}

static void gfx_draw_text(uint32_t *buf, int x, int y, const char *s, uint32_t fg, int scale) {
    int adv = 6 * scale;
    int cx = x;
    while (*s) {
        gfx_draw_char(buf, cx, y, *s, fg, scale);
        cx += adv;
        s++;
    }
}

#endif
