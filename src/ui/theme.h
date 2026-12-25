/*
 * frank-spectrum — the menus' colours and palette layout, the Spectrum's: the
 * black of its case, white letters, what is chosen in its bright cyan, and the
 * four stripes from the case's corner for the edges.
 *
 *   0..15    flat colours
 *   16..127  seven 16-step ramps for anti-aliased text and shapes, each from
 *            the colour it is drawn on to its own
 *   128..143 the header and footer ramp (bar -> white): never faded
 *   144..175 two more ramps: white -> page, bar -> a pill on it
 *   176..234 a picture (the browser's 16 colours, the welcome's scene)
 *   235..238 the stripes
 *   240..255 the Spectrum's 16 colours, bright ones from 248
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdint.h>

#define C_BG        0
#define C_BAR       1
#define C_CARD      2
#define C_DIVIDER   3
#define C_ACCENT    4
#define C_ACCENT_DARK 5
#define C_WHITE     6
#define C_BLACK     7
#define C_GREY      8
#define C_GREY_MID  9
#define C_GREY_DARK 10
#define C_SEL       11  /* a chosen row */
#define C_GOLD      12  /* folders */
#define C_SEL_DIM   13
#define C_GOLD_DARK 14

#define RAMP_TEXT   16  /* page -> text */
#define RAMP_MUTED  32  /* page -> secondary text */
#define RAMP_ACCENT 48  /* page -> cyan (the chosen row) */
#define RAMP_SHADOW 64  /* page -> black */
#define RAMP_CARD   80  /* page -> card */
#define RAMP_ONCARD 96  /* card -> text */
#define RAMP_ONSEL  112 /* chosen row -> its text */
#define RAMP_CHROME 128 /* bar -> white */

#define RAMP_ONWHITE 144 /* white -> page: a label on a white button */
#define RAMP_BARDARK 160 /* bar -> a pill on it */

#define ART_BASE    176
#define ART_COLORS  59
#define C_STRIPE    235 /* 4 */
#define ZX_BASE     240

#define RGB_PAGE      0x000000U
#define RGB_BAR       0x1C1C24U
#define RGB_CARD      0x343440U
#define RGB_DIVIDER   0x30303AU
#define RGB_TEXT      0xF4F4F4U
#define RGB_MUTED     0x9C9CA8U
#define RGB_ACCENT    0x20D8E0U
#define RGB_ACCENT_DARK 0x0C5458U
#define RGB_ONSEL     0x000000U
#define RGB_GREY      0xB0B0B8U
#define RGB_GREY_MID  0x74747FU
#define RGB_GREY_DARK 0x44444EU
#define RGB_SEL       RGB_ACCENT
#define RGB_SEL_DIM   0x24343AU
#define RGB_GOLD      0xF4D030U
#define RGB_GOLD_DARK 0x9A7C14U
#define RGB_PILL      0x444450U
#define RGB_SHADOW    0x000000U

/* red, yellow, green, cyan */
extern const uint32_t theme_stripes[4];
/* the Spectrum's colour i (8 to 15 are the bright ones), 0xRRGGBB */
uint32_t theme_zx(int i);
/* The menus' palette into pal_master (the art entries left alone) */
void theme_load_palette(void);
/* The four stripes, leaning as they do on the case: each w wide, h high, and `lean`
 * further right at the top than at the bottom */
void theme_draw_stripes(int x, int y, int w, int h, int lean);
