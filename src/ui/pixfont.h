/*
 * frank-spectrum — the menus' pixel font: the Spectrum's own letters, 8x8, each
 * pixel drawn as a scale x scale square. For the logo, the headings, the
 * catalogues and the welcome screen; running text is Inter (font.h).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define PIX_W 8
#define PIX_H 8

/* The letters: 96 of 8 bytes, from the space on, as they are at #3D00 of the
 * 48K's ROM. Set before anything is drawn. */
extern const uint8_t *pix_font;
const uint8_t *pix_glyph(int c);

/* Width of s at scale, in pixels (every character PIX_W) */
int pix_width(const char *s, int scale);
/* s with its top at y; rows: PIX_H palette indices, one per glyph row (a
 * gradient down the letters), or NULL for c everywhere; shadow: a palette
 * index for a drop shadow scale pixels right and down, or -1; bold: every
 * stroke a pixel wider, for the big ones. Returns the x after it. */
int pix_draw(int x, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow, bool bold);
/* Centred on cx, bold */
void pix_draw_center(int cx, int y, const char *s, int scale, uint8_t c, const uint8_t *rows, int shadow);
