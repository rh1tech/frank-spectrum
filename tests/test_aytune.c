/*
 * frank-spectrum: a small AY file of two songs, made here
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>
#include "aytune.h"
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), low[32768], font[768], file[256];
static int failed;
static void check(bool ok, const char *what) { if (!ok) { failed++; printf("wrong: %s\n", what); } }
static void be(int at, int v) { file[at] = (uint8_t)(v >> 8); file[at + 1] = (uint8_t)v; }
static void to(int at, int target) { be(at, target - at); }

int main(void)
{
    /* init: A (the song's HiReg) to AY register 0; player: counts at #9000, and 15 to register 8 */
    static const uint8_t code[] = { 0x01, 0xFD, 0xFF, 0x1E, 0x00, 0xED, 0x59, 0x06, 0xBF, 0xED, 0x79, 0xC9, 0, 0, 0, 0,
                                    0x21, 0x00, 0x90, 0x34, 0x01, 0xFD, 0xFF, 0x3E, 0x08, 0xED, 0x79, 0x06, 0xBF, 0x3E, 0x0F, 0xED, 0x79, 0xC9 };
    memcpy(file, "ZXAYEMUL", 8);
    to(12, 200); to(14, 200);
    file[16] = 1;
    to(18, 20);
    memcpy(file + 200, "me", 3);
    for (int i = 0; i < 2; i++) {
        const int s = 30 + i * 14;
        to(20 + i * 4, 200); to(22 + i * 4, s);
        be(s + 4, i ? 0 : 60);
        file[s + 8] = (uint8_t)(0x40 + i);
        to(s + 10, 60); to(s + 12, 70);
    }
    be(60, 0xBFF0); be(62, 0x8000); be(64, 0x8010);
    be(70, 0x8000); be(72, sizeof code); to(74, 100);
    memcpy(file + 100, code, sizeof code);

    zx.fb = fb;
    check(aytune_open(file, sizeof file, low, font), "it opens");
    check(aytune_songs() == 2, "two songs");
    for (int i = 0; i < 50; i++) { zx_frame(); aytune_frame(); }
    check(sound_ay_reg(0, 0) == 0x40 && sound_ay_reg(0, 8) == 15, "the start and the player have run");
    check(zx_peek(0x9000) >= 49 && zx_peek(0x9000) <= 50, "the player runs once a frame");
    for (int i = 0; i < 20; i++) { zx_frame(); aytune_frame(); }
    check(sound_ay_reg(0, 0) == 0x41, "60 frames on, the second song");
    zx.keys[5] = 0x1E;
    zx_frame(); aytune_frame(); zx_frame(); aytune_frame();
    check(sound_ay_reg(0, 0) == 0x40, "P: back to the first, and no further");
    aytune_close();
    for (int n = 0; n < 200; n++) {         /* broken ones: refused or played, nothing worse */
        if (aytune_open(file, (size_t)n, low, font)) for (int i = 0; i < 3; i++) { zx_frame(); aytune_frame(); }
        aytune_close();
    }
    printf("%s: aytune\n", failed ? "FAIL" : "PASS");
    return failed != 0;
}
