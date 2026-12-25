/*
 * frank-spectrum: Gigascreen: two pictures in the place of one, three in a row. And ULAplus where a Timex is 512
 * across: its colours are 24 to 31 of the 64, the border the paper's
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zx.h"

static uint8_t fb[4][ZX_FB] __attribute__((aligned(4))), was[4][ZX_FB] __attribute__((aligned(4)));

static int plain(const uint8_t *p, int x, int y) { return zx_pixel(p, x * 2, y); }
static bool marked(const uint8_t *p, int x, int y) { return p[ZX_PICTURE + y * 8 + (x >> 6)] >> (x >> 3 & 7) & 1; }

/* OUT 255,30: ink 3 in 512 across, so 27, and paper 28 */
static int plus_512(void)
{
    static const uint8_t code[] = { 0xF3, 0x21, 0x00, 0x40, 0x36, 0xF0, 0x3E, 0x1E, 0xD3, 0xFF, 0x18, 0xFE };
    static uint8_t rom[16384];
    int bad = 0;
    memcpy(rom, code, sizeof code);
    memset(fb[0], 0, ZX_FB);
    zx.fb = fb[0];
    zx_init(ZX_TC2048, rom);
    zx.extras |= EXTRA_ULAPLUS;
    zx.plus_on = true;
    zx_frame();
    zx_frame();
    for (int y = 0; y < ZX_H; y++) for (int x = 0; x < ZX_W * 2; x++) {
        const bool ink = y == ZX_BORDER_Y && x >= (ZX_W - 256) && x < (ZX_W - 256) + 4;
        bad += zx_pixel(fb[0], x, y) != 16 + (ink ? 27 : 28);
    }
    printf("%s: ULAplus in 512 across, %d pixels wrong\n", bad ? "FAIL" : "PASS", bad);
    return bad;
}

int main(void)
{
    int bad = 0;
    long both = 0;
    srand(3);
    for (int n = 0; n < 4; n++) for (int i = 0; i < ZX_PICTURE; i += 4) {
        const int ink = rand() & 15, paper = rand() & 15, bits = rand() % 4 ? rand() & 255 : 0, many = rand() % 50 == 0;
        for (int k = 0; k < 4; k++)
            was[n][i + k] = many ? (uint8_t)rand() : (uint8_t)((bits << (k * 2) & 0x80 ? ink : paper) << 4 | (bits << (k * 2) & 0x40 ? ink : paper));
        if (n && rand() % 3 == 0) memcpy(was[n] + i, was[n - 1] + i, 4);
    }
    memcpy(fb, was, sizeof fb);
    for (int n = 1; n < 4; n++) {
        zx_mix(fb[n], fb[n - 1], n > 1);
        for (int y = 0; y < ZX_H; y++) for (int x = 0; x < ZX_W; x++) {
            const uint8_t *const u = fb[n] + y * ZX_STRIDE + (x >> 3) * 4;
            bad += zx_mixed_pixel(fb[n], x, y) != plain(was[n], x, y);
            if (!marked(fb[n], x, y)) continue;
            both++;
            bad += (u[0] << (x & 7) & 0x80 ? u[2] >> 4 : u[2] & 15) != plain(was[n - 1], x, y);
        }
    }
    zx_unmix(fb[3]);
    bad += memcmp(fb[3], was[3], ZX_FB) != 0;
    if (both < ZX_W * ZX_H) bad++;                  /* more than a third of them */
    printf("%s: Gigascreen, %ld pixels of two pictures, %d wrong\n", bad ? "FAIL" : "PASS", both, bad);
    return (plus_512() | bad) != 0;
}
