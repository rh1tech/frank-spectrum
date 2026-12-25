/*
 * frank-spectrum — the menus' palette (see theme.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "theme.h"

#include "gfx.h"
#include "palette.h"

const uint32_t theme_stripes[4] = {0xE02828U, 0xF8D820U, 0x28B048U, 0x20A8E0U};

uint32_t theme_zx(int i) {
    const uint32_t v = i & 8 ? 0xFF : 0xCC;
    return (i & 2 ? v << 16 : 0) | (i & 4 ? v << 8 : 0) | (i & 1 ? v : 0);
}

void theme_load_palette(void) {
    static const struct { uint8_t i; uint32_t rgb; } flat[] = {
        {C_BG, RGB_PAGE}, {C_BAR, RGB_BAR}, {C_CARD, RGB_CARD}, {C_DIVIDER, RGB_DIVIDER}, {C_ACCENT, RGB_ACCENT},
        {C_ACCENT_DARK, RGB_ACCENT_DARK}, {C_WHITE, RGB_TEXT}, {C_BLACK, 0}, {C_GREY, RGB_GREY},
        {C_GREY_MID, RGB_GREY_MID}, {C_GREY_DARK, RGB_GREY_DARK}, {C_SEL, RGB_SEL}, {C_GOLD, RGB_GOLD},
        {C_SEL_DIM, RGB_SEL_DIM}, {C_GOLD_DARK, RGB_GOLD_DARK}};
    for (unsigned i = 0; i < sizeof flat / sizeof flat[0]; i++) pal_set(flat[i].i, flat[i].rgb);
    pal_ramp(RAMP_TEXT, RGB_PAGE, RGB_TEXT);
    pal_ramp(RAMP_MUTED, RGB_PAGE, RGB_MUTED);
    pal_ramp(RAMP_ACCENT, RGB_PAGE, RGB_ACCENT);
    pal_ramp(RAMP_SHADOW, RGB_PAGE, RGB_SHADOW);
    pal_ramp(RAMP_CARD, RGB_PAGE, RGB_CARD);
    pal_ramp(RAMP_ONCARD, RGB_CARD, RGB_TEXT);
    pal_ramp(RAMP_ONSEL, RGB_SEL, RGB_ONSEL);
    pal_ramp(RAMP_CHROME, RGB_BAR, RGB_TEXT);
    pal_ramp(RAMP_ONWHITE, RGB_TEXT, RGB_PAGE);
    pal_ramp(RAMP_BARDARK, RGB_BAR, RGB_PILL);
    for (int i = 0; i < 4; i++) pal_set(C_STRIPE + i, theme_stripes[i]);
    for (int i = 0; i < 16; i++) pal_set(ZX_BASE + i, theme_zx(i));
}

void theme_draw_stripes(int x, int y, int w, int h, int lean) {
    for (int j = 0; j < h; j++) {
        const int at = x + (h - 1 - j) * lean / (h > 1 ? h - 1 : 1);
        for (int i = 0; i < 4; i++) gfx_fill(at + i * w, y + j, w, 1, (uint8_t)(C_STRIPE + i));
    }
}
