/*
 * frank-spectrum: the 48K's ROM loads a program from a recorder: from its edges' times, with a tape that runs unevenly
 * and frames that are done sooner or later than the wall's
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cassette.h"
#include "zx.h"

static uint32_t times[200000];
static int edges;
static double at = 3e6, speed;          /* us */
static void pulse(int t) { at += t / 3.5 * speed * (1 + (rand() % 100 - 50) / 2000.0); times[edges++] = (uint32_t)(at + rand() % 4); }

static void block(uint8_t flag, const uint8_t *p, int n)
{
    uint8_t sum = flag;
    for (int i = 0; i < (flag ? 3223 : 8063); i++) pulse(2168);
    pulse(667); pulse(735);
    for (int i = -1; i <= n; i++) {
        const uint8_t v = i < 0 ? flag : i < n ? p[i] : sum;
        if (i >= 0 && i < n) sum ^= v;
        for (int b = 7; b >= 0; b--) { pulse(v >> b & 1 ? 1710 : 855); pulse(v >> b & 1 ? 1710 : 855); }
    }
    at += 1e6;
}

static void frame(double *wall, int *next)
{
    /* the interrupts of the time that the frame before took */
    while (*next < edges && times[*next] <= (uint32_t)*wall) { cassette_edge(times[*next], !(*next & 1)); ++*next; }
    cassette_frame((uint32_t)*wall + (uint32_t)(rand() % 3000));
    zx.ear = cassette_ear;
    zx_frame();
    *wall += 19968 + 3;                 /* and the display is a little slow */
}

static bool try(double s)
{
    static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[16384];
    /* 10 PRINT 7*6 */
    static const uint8_t program[] = { 0, 10, 18, 0, 0xF5, '7', 14, 0, 0, 7, 0, 0, '*', '6', 14, 0, 0, 6, 0, 0, 0x3A, 13 };
    uint8_t head[17] = { 0, 'f', 'o', 'r', 't', 'y', ' ', 't', 'w', 'o', ' ', sizeof program, 0, 10, 0, sizeof program, 0 };
    double wall = 0;
    int next = 0;
    const uint8_t *const answer = zx_ram[5];
    static const uint8_t four[8] = { 0, 8, 0x18, 0x28, 0x48, 0x7E, 8, 0 };
    FILE *f = fopen("roms/48.rom", "rb");
    if (!f || fread(rom, 1, sizeof rom, f) != sizeof rom) return false;
    fclose(f);
    edges = 0; at = 5e6; speed = s;
    block(0, head, 17);
    block(0xFF, program, sizeof program);
    zx.fb = fb;
    zx_init(ZX_48, rom);
    for (int i = 0; i < 100; i++) frame(&wall, &next);
    for (int k = 0; k < 4; k++) {               /* LOAD "", ENTER */
        if (k == 1 || k == 2) { zx.keys[7] &= (uint8_t)~2; zx.keys[5] &= (uint8_t)~1; }
        else if (k == 0) zx.keys[6] &= (uint8_t)~8;
        else if (k == 3) zx.keys[6] &= (uint8_t)~1;
        for (int i = 0; i < 5; i++) frame(&wall, &next);
        memset(zx.keys, 0x1F, sizeof zx.keys);
        for (int i = 0; i < 7; i++) frame(&wall, &next);
    }
    while (next < edges) frame(&wall, &next);
    for (int i = 0; i < 100; i++) frame(&wall, &next);
    for (int k = 0; k < 2; k++) {               /* RUN, ENTER */
        if (k) zx.keys[6] &= (uint8_t)~1; else zx.keys[2] &= (uint8_t)~8;
        for (int i = 0; i < 5; i++) frame(&wall, &next);
        memset(zx.keys, 0x1F, sizeof zx.keys);
        for (int i = 0; i < 20; i++) frame(&wall, &next);
    }
    for (int i = 0; i < 8; i++) if (answer[i << 8] != four[i]) return false;
    return true;
}

int main(void)
{
    static const double speeds[] = { 1, 0.95, 1.05 };
    int bad = 0;
    for (int i = 0; i < 3; i++) { const bool ok = try(speeds[i]); printf("%s: a tape at %.0f %% of its speed\n", ok ? "ok" : "FAIL", 100 / speeds[i]); bad += !ok; }
    printf("%s: a real recorder\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
