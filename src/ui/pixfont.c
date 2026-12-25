/*
 * frank-spectrum — the menus' pixel font (see pixfont.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "pixfont.h"

#include <string.h>

#include "gfx.h"

const uint8_t *pix_font;

const uint8_t *pix_glyph(int c) { return pix_font + (c < 32 || c > 127 ? '?' - 32 : c - 32) * 8; }

int pix_width(const char *s, int scale) { return (int)strlen(s) * PIX_W * scale; }

static int draw_pass(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, bool bold) {
    for (; *s; s++, x += PIX_W * scale) {
        const uint8_t *g = pix_glyph((unsigned char)*s);
        for (int j = 0; j < PIX_H; j++) {
            const int bits = bold ? g[j] | g[j] >> 1 : g[j];
            for (int i = 0; i < PIX_W; i++)
                if (bits & (0x80 >> i)) gfx_fill(x + i * scale, y + j * scale, scale, scale, rows ? rows[j] : c);
        }
    }
    return x;
}

int pix_draw(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow, bool bold) {
    if (shadow >= 0) draw_pass(x + scale, y + scale, s, scale, (uint8_t)shadow, NULL, bold);
    return draw_pass(x, y, s, scale, c, rows, bold);
}

void pix_draw_center(int cx, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow) {
    pix_draw(cx - pix_width(s, scale) / 2, y, s, scale, c, rows, shadow, true);
}
