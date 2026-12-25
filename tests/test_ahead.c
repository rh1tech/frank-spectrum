/*
 * frank-spectrum: a frame run ahead leaves nothing behind: not in the machine, the picture that follows, or the sound;
 * and it is the frame that then comes, if the keys stay as they are
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "ahead.h"
#include "beam.h"
#include "tape.h"
#include "zx.h"

enum { FRAMES = 1200 };
static uint8_t fb[ZX_FB] __attribute__((aligned(4))), next[ZX_FB], room[AHEAD_ROOM] __attribute__((aligned(8)));
static uint32_t h;
static void mix(const void *p, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 16777619u; }

static void play(int model, const uint8_t *rom, bool ahead, uint32_t *sums, int *wrong, int *checked)
{
    static int16_t pcm[2200];
    bool known = false;
    int left = 0;
    srand(7);
    memset(fb, 0, sizeof fb);
    memset(zx_ram, 0, sizeof zx_ram);
    zx.fb = fb;
    zx_init(model, rom);
    while (sound_render(pcm)) { }
    for (int f = 0; f < FRAMES; f++) {
        int n;
        const bool same = left > 0;
        if (!left--) {
            memset(zx.keys, 0x1F, sizeof zx.keys);
            if (rand() % 3) zx.keys[rand() & 7] &= (uint8_t)~(1 << rand() % 5);
            if (rand() % 4 == 0) zx.keys[7] &= (uint8_t)~2;
            left = 3 + rand() % 6;
        }
        zx_frame();
        if (known && same) { (*checked)++; *wrong += memcmp(fb, next, ZX_PICTURE) != 0; }
        h = 2166136261u;
        mix(fb, ZX_PICTURE);
        mix(zx_ram, sizeof zx_ram);
        mix(&zx.cpu, offsetof(z80_t, left));
        mix(&zx.t, sizeof zx.t);
        while ((n = sound_render(pcm))) mix(pcm, (size_t)n * 4);
        sums[f] = h;
        known = ahead && ahead_can();
        if (known) { ahead_frame(room); memcpy(next, fb, ZX_FB); }
    }
}

int main(void)
{
    static const struct { int model; const char *rom; int k; } them[] = { { ZX_48, "roms/48.rom", 16 }, { ZX_128, "roms/128.rom", 32 },
        { ZX_PLUS3, "roms/plus3.rom", 64 }, { ZX_PENTAGON, "testdata/roms/pentagon.rom", 32 } };
    /* each time in a process of its own: nothing is left from the last one */
    uint32_t *const a = mmap(NULL, (2 * FRAMES + 2) * 4, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0), *const b = a + FRAMES;
    int *const count = (int *)(b + FRAMES);
    static uint8_t rom[65536];
    int bad = 0;
    for (unsigned i = 0; i < sizeof them / sizeof them[0]; i++) {
        FILE *f = fopen(them[i].rom, "rb");
        int first = -1, wrong, checked;
        if (!f || !fread(rom, 1, sizeof rom, f)) { printf("SKIP: no %s\n", them[i].rom); continue; }
        fclose(f);
        count[0] = count[1] = 0;
        for (int k = 0; k < 2; k++) if (!fork()) { play(them[i].model, rom, k, k ? b : a, count, count + 1); _exit(0); }
        while (wait(NULL) > 0) { }
        wrong = count[0]; checked = count[1];
        for (int k = 0; k < FRAMES && first < 0; k++) if (a[k] != b[k]) first = k;
        printf("%s: %s, first difference %d; %d of %d frames not foreseen\n", first >= 0 || wrong || !checked ? "FAIL" : "PASS",
               zx_models[them[i].model].id, first, wrong, checked);
        bad += first >= 0 || wrong || !checked;
    }
    printf("%s: run ahead\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
