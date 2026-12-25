/*
 * frank-spectrum: the whole machine, for comparing one build with another
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Boots each model, types, loads a tape if there is one, and prints a checksum of
 * picture, memory, registers, sound and time every 25 frames. The board's assembly
 * core under QEMU has to print what the C core does on this computer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "tape.h"
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[32768], tap[40000];
static int16_t pcm[2200];
static uint32_t hash;

static void add(const void *data, size_t n)
{
    const uint8_t *p = data;
    while (n--) hash = (hash ^ *p++) * 16777619u;
}

static size_t load(const char *name, void *to, size_t max)
{
    FILE *f = fopen(name, "rb");
    size_t n = 0;
    if (f) { n = fread(to, 1, max, f); fclose(f); }
    return n;
}

static void run(int model, const char *file, const char *tape, int frames)
{
    size_t size;
    if (!load(file, rom, sizeof rom)) { printf("SKIP: no %s\n", file); return; }
    zx.fb = fb;
    zx_init(model, rom);
    size = load(tape, tap, sizeof tap);
    hash = 2166136261u;
    for (int i = 0; i < frames; i++) {
        /* 48: J, SYMBOL SHIFT P twice, ENTER is LOAD ""; 128: ENTER is its loader */
        static const uint8_t keys[4] = { 0x63, 0x50, 0x50, 0x60 };
        const int k = model == ZX_48 ? (i - 120) / 14 : i >= 200 && i < 214 ? 3 : -1;
        memset(zx.keys, 0x1F, sizeof zx.keys);
        if (i >= 120 && k >= 0 && k < 4 && (i - 120) % 14 < 6) {
            zx.keys[keys[k] >> 4] &= (uint8_t)~(1 << (keys[k] & 15));
            if (keys[k] == 0x50) zx.keys[7] &= (uint8_t)~2;
        }
        if (i == 220 && tape_insert(tap, size)) tape_play(true);
        zx_frame();
        add(fb, ZX_PICTURE);
        add(pcm, (size_t)sound_render(pcm) * 4);
        if (i % 25 == 24) {
            const uint16_t r[8] = { zx.cpu.pc.w, zx.cpu.sp.w, zx.cpu.af.w, zx.cpu.bc.w, zx.cpu.de.w, zx.cpu.hl.w, zx.cpu.wz.w,
                                    (uint16_t)(zx.cpu.i << 8 | zx.cpu.r) };
            add(zx_ram, sizeof zx_ram);
            add(r, sizeof r);
            add(&zx.t, sizeof zx.t);
            printf("%s %d %08x pc %04x t %d\n", zx.model->id, i + 1, (unsigned)hash, zx.cpu.pc.w, zx.t);
        }
    }
}

/* a disk through TR-DOS: paging at an opcode fetch, the controller's ports */
static uint8_t trdos[16384], trd[110000];
static void *room(size_t n)
{
#ifdef __arm__
    (void)n;
    return (void *)0x80000000u;             /* the AN505's 16 MB */
#else
    return malloc(n);
#endif
}
static void boot(int model, const char *file, const char *name, int frames)
{
    const size_t size = load(name, trd, sizeof trd);
    if (!size || !load(file, rom, sizeof rom) || !load("testdata/roms/trdos.rom", trdos, sizeof trdos)) return;
    disk_malloc = room;
    zx.fb = fb;
    zx_init(model, rom);
    zx_trdos(trdos);
    if (!disk_insert(0, name, trd, size)) { printf("no disk\n"); return; }
    zx_trdos_boot();
    for (int i = 0; i < frames; i++) {
        zx_frame();
        add(fb, ZX_PICTURE);
        if (i % 50 != 49) continue;
        add(zx_ram, sizeof zx_ram);
        printf("disk %d %08x pc %04x t %d\n", i + 1, (unsigned)hash, zx.cpu.pc.w, zx.t);
    }
}

int main(void)
{
    run(ZX_48, "roms/48.rom", "testdata/ula/FPGA48all.tap", 700);
    run(ZX_128, "roms/128.rom", "testdata/ula/ula128.tap", 700);
    run(ZX_PENTAGON, "testdata/roms/pentagon.rom", "testdata/ula/ula128.tap", 300);
    boot(ZX_128, "roms/128.rom", "testdata/disks/shock.trd", 700);
    return 0;
}
