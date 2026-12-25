/*
 * frank-spectrum: a General Sound with its own firmware: does it start, count its memory, answer, and play
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gs.h"
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[32768], card[32768], ram[2048 * 1024];
static int16_t pcm[2 * 44100 * 2];
static int failed, t;

static void expect(const char *what, double got, double want, double tolerance)
{
    const int bad = fabs(got - want) > tolerance;
    failed += bad;
    printf("%s %s: %.2f, %.2f expected\n", bad ? "FAIL" : "ok  ", what, got, want);
}

static int n;
static void end(void) { sound_frame_end(); extra_time((int)zx.frame_t); zx.frames++; t = 0; if (n > 44100) n = 0; n += sound_render(pcm + 2 * n); }
static void step(int d) { if ((t += d) >= (int)zx.frame_t) end(); }
static uint8_t in(uint16_t port) { uint8_t v = 0; step(11); extra_in(port, t, &v); return v; }
static void out(uint16_t port, uint8_t v) { step(11); extra_out(port, v, t); }

/* as the programs do it: how long it took, or -1 */
static int until(int bit, int value) { for (int i = 0; i < 400000; i++) if ((in(0xBB) & bit) == value) return i; return -1; }
static bool order(uint8_t v) { out(0xBB, v); return until(1, 0) >= 0; }
static bool data(uint8_t v) { out(0xB3, v); return until(0x80, 0) >= 0; }
static int reply(void) { return until(0x80, 0x80) < 0 ? -1 : in(0xB3); }

int main(int argc, char **argv)
{
    FILE *const f = fopen(argc > 1 ? argv[1] : "testdata/roms/gs105b.rom", "rb");
    if (!f || fread(card, 1, sizeof card, f) != sizeof card) { printf("SKIP: no gs105b.rom\n"); return 0; }
    zx.fb = fb;
    zx_init(ZX_PENTAGON, rom);
    if (!gs_plug(card, ram, sizeof ram)) return 1;
    zx.extras = EXTRA_GS;
    extra_reset();
    for (int i = 0; i < 600; i++) end();                /* its memory test takes ten seconds, as it did */
    if (in(0xBB) & 0x80) in(0xB3);
    expect("it takes an order", order(0x23), 1, 0);     /* how many pages */
    expect("pages of 32 KB besides its own", reply(), 62, 0);
    expect("another", order(0x20), 1, 0);               /* how much memory */
    { const int a = reply(), b = reply(), c = reply(); printf("     %02X %02X %02X\n", a, b, c); expect("KB of memory", (a | b << 8 | c << 16) / 1024., 2048 - 48, 17); }

    /* a square of 64 bytes as a sample, looped, at note 60's 8 kHz or so: only that something regular is played */
    order(0x38); { const int handle = in(0xB3);       /* that one comes without the flag */ expect("a sample's number", handle, 1, 0);
    order(0xD1);
    for (int i = 0; i < 4096; i++) data(i & 32 ? 0xFF : 0x00);
    order(0xD2);
    data((uint8_t)handle); order(0x39); }
    n = 0;
    for (int i = 0; i < 12; i++) end();
    {
        int high = 0, low = 0, edges = 0;
        for (int i = 1; i < 6000; i++) {
            const int a = pcm[i * 2] + pcm[i * 2 + 1], b = pcm[i * 2 - 2] + pcm[i * 2 - 1];
            if (a > high) high = a;
            if (a < low) low = a;
            if (a > 0 && b <= 0) edges++;
        }
        printf("     %d to %d, %d periods in 136 ms\n", low, high, edges);
        expect("it is heard", high > 1000 && low < -1000 && edges >= 15 && edges <= 25, 1, 0);
    }
    printf("%s: General Sound\n", failed ? "FAIL" : "PASS");
    return failed != 0;
}
