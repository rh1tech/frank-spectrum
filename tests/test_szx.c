/*
 * frank-spectrum: a machine that was saved and loaded goes on as the one that was not, picture, memory and time
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "snapshot.h"
#include "szx.h"
#include "tape.h"
#include "zx.h"

static uint8_t rom[65536], trdos[16384], more[56 * 16384], fb[ZX_FB] __attribute__((aligned(4))), file[2000000], tap[200000], trd[700000];
static size_t n;
static int failed, total;

static bool put(const void *p, size_t k) { if (n + k > sizeof file) return false; memcpy(file + n, p, k); n += k; return true; }
static size_t load(const char *name, void *to, size_t max)
{
    FILE *f = fopen(name, "rb");
    size_t k = 0;
    if (f) { k = fread(to, 1, max, f); fclose(f); }
    return k;
}
static uint32_t go(int frames, int key)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < frames; i++) {
        memset(zx.keys, 0x1F, sizeof zx.keys);
        if (i % 20 > 14) zx.keys[key >> 4] &= (uint8_t)~(1 << (key & 15));
        zx_frame();
        for (int j = 0; j < ZX_PICTURE; j++) h = (h ^ fb[j]) * 16777619u;
    }
    for (unsigned i = 0; i < zx.model->ram_banks; i++) for (int j = 0; j < 16384; j++) h = (h ^ zx_bank(i)[j]) * 16777619u;
    for (int i = 0; i < 32; i++) h = (h ^ sound_ay_reg(i >> 4, i & 15)) * 16777619u;
    return (h ^ (uint32_t)zx.t ^ (uint32_t)zx.cpu.pc.w << 16 ^ zx.cpu.r) * 16777619u;
}

static void start(int model)
{
    zx.fb = fb;
    zx_init(model, rom);
    if (trdos[0] && !zx.trdos && !zx.model->fdc) zx_trdos(trdos);
}

static uint8_t own[16384], room[16384];

int main(void)
{
    static const struct { int model; const char *rom, *tape, *disk; int before; } runs[] = {
        { ZX_48, "roms/48.rom", NULL, NULL, 130 }, { ZX_48, "roms/48.rom", "testdata/ula/ula48.tap", NULL, 1500 },
        { ZX_128, "roms/128.rom", NULL, NULL, 333 }, { ZX_128, "roms/128.rom", "testdata/ula/ula128.tap", NULL, 1500 },
        { ZX_PLUS2, "roms/plus2.rom", NULL, NULL, 200 }, { ZX_PLUS2A, "roms/plus3.rom", NULL, NULL, 260 }, { ZX_PLUS3, "roms/plus3.rom", NULL, NULL, 260 },
        { ZX_PENTAGON, "testdata/roms/pentagon.rom", NULL, NULL, 233 }, { ZX_PENTAGON, "testdata/roms/pentagon.rom", NULL, "disk", 47 },
        { ZX_PENTAGON512, "testdata/roms/pentagon.rom", NULL, NULL, 233 }, { ZX_PENTAGON1024, "testdata/roms/pentagon.rom", NULL, NULL, 233 },
        { ZX_SCORPION, "testdata/roms/scorpion.rom", NULL, NULL, 301 }, { ZX_SCORPIONTP, "testdata/roms/scorpion.rom", NULL, NULL, 77 },
        { ZX_TC2048, "testdata/roms/tc2048.rom", NULL, NULL, 99 }, { ZX_TC2068, "testdata/roms/tc2068.rom", NULL, NULL, 170 } };
    zx_more = more;
    load("testdata/roms/trdos.rom", trdos, sizeof trdos);
    for (unsigned i = 0; i < sizeof runs / sizeof runs[0]; i++) {
        const int m = runs[i].model;
        uint32_t a, b;
        size_t size;
        if (load(runs[i].rom, rom, sizeof rom) != zx_models[m].rom_k * 1024u) { printf("SKIP: no %s\n", runs[i].rom); continue; }
        start(m);
        if (runs[i].tape) {
            size = load(runs[i].tape, tap, sizeof tap);
            go(m == ZX_48 ? 120 : 250, 0x70);
            /* its code, as if it had been loaded: any bytes will do, if they run */
            memcpy(zx_ram[2], tap + 100, size > 8000 ? 8000 : size);
            zx.cpu.pc.w = 0x8000;
        }
        if (runs[i].disk) {
            /* in the middle of a sector */
            for (unsigned k = 0; k < 2544 * 256; k++) trd[k] = (uint8_t)(k * 7);
            memset(trd, 0, 4096);
            memcpy(trd, "boot    B\0\0\0\2\2\0\1", 16);
            memcpy(trd + 0x8E1, "\0\2\x16\1\xEE\x09\x10", 7);
            if (!disk_insert(0, "a.trd", trd, 655360)) printf("no disk\n");
            zx_trdos_boot();
        }
        if (!i) {                       /* a cartridge, and ULAplus's colours */
            szx_if2 = room;
            memcpy(own, rom, sizeof own);
            own[0x1539] ^= 1;
            zx.if2 = own;
            zx.extras |= EXTRA_ULAPLUS;
            for (int k = 0; k < 64; k++) { extra_out(0xBF3B, (uint8_t)k, 0); extra_out(0xFF3B, (uint8_t)(k * 5), 0); }
            zx.plus_on = true;
            zx_reset();
            zx.plus_on = true;
        }
        go(runs[i].before, 0x60);
        n = 0;
        total++;
        if (!szx_save(m, put)) { failed++; printf("%s: not saved\n", zx.model->id); continue; }
        a = go(150, 0x60);
        start(m);
        go(13, 0x31);
        start(m);
        if (snapshot_model("x.szx", file, n) != m || !snapshot_load("x.szx", file, n)) { failed++; printf("%s: not loaded\n", zx.model->id); continue; }
        if (!i && (!zx.if2 || memcmp(zx.if2, own, sizeof own) || !zx.plus_on || zx.plus[63] != (uint8_t)(63 * 5))) { failed++; printf("wrong: the cartridge or the colours are lost\n"); }
        b = go(150, 0x60);
        if (a != b) { failed++; printf("wrong: %s after %d frames goes on differently\n", zx.model->id, runs[i].before); }
        for (size_t k = 0; k < 3000; k += 7) snapshot_load("x.szx", file, k);      /* cut short */
    }
    printf("%s: szx, %d machines, %d wrong\n", failed ? "FAIL" : "PASS", total, failed);
    return failed != 0;
}
