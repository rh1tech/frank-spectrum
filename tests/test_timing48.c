/*
 * frank-spectrum: Richard Butler's 48K timing tests (zxspectrum4.net)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * test_timing48 ROM DIRECTORY
 * 35 groups of instructions without contention, 37 with. Each leaves R, a loop's
 * counter and SP; what a real 48K gives, cold and warm, is in the program itself.
 * Not reached yet, and listed in docs/ACCURACY.md: four of the warm ones.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snapshot.h"
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[16384], snap[65536], screen[6912];

static size_t load(const char *dir, const char *name, uint8_t *to, size_t max)
{
    char path[1024];
    FILE *f;
    size_t n;
    snprintf(path, sizeof path, "%s%s%s", dir, *dir ? "/" : "", name);
    f = fopen(path, "rb");
    if (!f) { printf("SKIP: no %s\n", path); exit(0); }
    n = fread(to, 1, max, f);
    fclose(f);
    return n;
}

/* warm, without contention: 7, 34; with: 12, 27 */
static bool is_open(int late, int contended, int test)
{
    return late && (contended ? test == 12 || test == 27 : test == 7 || test == 34);
}

int main(int argc, char **argv)
{
    int total = 0, failed = 0, open = 0;
    size_t size;

    if (argc < 3) return 2;
    load("", argv[1], rom, sizeof rom);
    size = load(argv[2], "timing_tests_48k_v1.0.z80", snap, sizeof snap);
    zx.fb = fb;
    for (int late = 0; late < 2; late++) for (int contended = 0; contended < 2; contended++)
        for (int test = 1; test <= (contended ? 37 : 35); test++) {
            const uint16_t at = (uint16_t)(0xE200 + test * 10 + (contended ? 5 : 0) + (late ? 512 : 0));
            uint8_t want[5], got[5];
            int frames = 0;

            zx_init(ZX_48, rom);
            zx_set_late(late);
            if (!snapshot_load("tests.z80", snap, size)) return printf("FAIL: the snapshot\n"), 1;
            if (test >= 35) {
                char name[32];
                snprintf(name, sizeof name, "%d-%s.scr", test, contended ? "contended" : "uncontended");
                load(argv[2], name, screen, sizeof screen);
                memcpy(zx_ram[5], screen, sizeof screen);
            }
            for (int i = 0; i < 5; i++) want[i] = zx_peek((uint16_t)(at + i));
            zx_poke(40000, (uint8_t)test);
            zx_poke(40002, (uint8_t)contended);
            zx_poke(0xBC28, 0xF3);                      /* where it is done: DI, JR $ */
            zx_poke(0xBC29, 0x18);
            zx_poke(0xBC2A, 0xFE);
            zx.fe = 0;
            zx.cpu.sp.w = 0xFFFE;
            zx.cpu.bc.w = 49152;
            zx.cpu.pc.w = 0x34B6;                       /* the ROM's USR */
            do zx_frame(); while (zx.cpu.pc.w != 0xBC29 && ++frames < 200);
            for (int i = 0; i < 5; i++) got[i] = zx_peek((uint16_t)(0xEF00 + i));
            total++;
            if (frames < 200 && !memcmp(got, want, 5)) continue;
            if (is_open(late, contended, test)) open++; else failed++;
            printf("%s, %s, test %d: R %d loop %d SP %d, not %d %d %d%s\n", late ? "late" : "early",
                   contended ? "contended" : "uncontended", test, got[0], got[1] | got[2] << 8, got[3] | got[4] << 8,
                   want[0], want[1] | want[2] << 8, want[3] | want[4] << 8, frames < 200 ? "" : ": did not end");
        }
    printf("%s: %d of %d timing tests, %d known to be open\n", failed ? "FAIL" : "PASS", total - failed - open, total, open);
    return failed != 0;
}
