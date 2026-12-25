/*
 * frank-spectrum: the ULA's timing against the documented measurements
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The numbers are from the Sinclair wiki's articles on contended memory, contended
 * I/O and the floating bus. Each case puts an instruction at a T-state of the frame
 * and looks at how long it takes, or at what it reads.
 */
#include <stdio.h>
#include <string.h>
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[65536];
static int failed, total;

static void expect(const char *what, int t, int got, int want)
{
    total++;
    if (got == want) return;
    if (failed++ < 40) printf("%s at %d on the %s: %d, not %d\n", what, t, zx.model->id, got, want);
}

/* the T-states of one instruction that begins at t */
static int run_at(int t, uint16_t pc, const char *code, int n)
{
    for (int i = 0; i < n; i++) zx_poke((uint16_t)(pc + i), (uint8_t)code[i]);
    ula_frame_start();
    zx.cpu.pc.w = pc;
    zx.cpu.state = 0;
    zx.cpu.irq = 0;
    zx.end = t + 1;
    return 1 - z80_core_run(&zx.cpu, 1);
}
#define RUN(t, pc, code) run_at(t, pc, code, sizeof(code) - 1)

/* the delay by the documentation: from T-state `first`, 192 lines */
static int documented(int t, int first, int line, const int *pattern, int length)
{
    if (t < first || t >= first + 192 * line || (t - first) % line >= length) return 0;
    return pattern[(t - first) % line % 8];
}

static void sweep(int first, int line, const int *pattern, int length, bool ferranti)
{
    const int frame = (int)zx.frame_t;
    for (int late = 0; late < 1 + ferranti; late++) {
        zx_set_late(late);
#define D(t) documented(t, first + late, line, pattern, length)
        for (int t = first - 300; t < frame - 60; t += t > first + 2 * line && t < first + 190 * line ? 97 : 1) {
            int u;
            /* NOP there: only the fetch */
            expect("NOP", t, RUN(t, 0x6000, "\0"), 4 + D(t));
            expect("NOP, not contended", t, RUN(t, 0x8000, "\0"), 4);
            /* LD (HL),A: the article's examples */
            zx.cpu.hl.w = 0x6590;
            expect("LD (HL),A", t, RUN(t, 0x8000, "\x77"), 7 + D(t + 4));
            u = t + D(t) + 4;
            zx.cpu.hl.w = 0x6590;
            expect("LD (HL),A, contended", t, RUN(t, 0x6000, "\x77"), u + D(u) + 3 - t);
            /* INC HL with I there: two T-states without MREQ */
            zx.cpu.i = 0x40;
            u = t + 4;
            if (ferranti) { u += D(u) + 1; u += D(u) + 1; } else u += 2;
            expect("INC HL, I = #40", t, RUN(t, 0x8000, "\x23"), u - t);
            zx.cpu.i = 0x3F;
            /* the four kinds of port; IN A,(n) begins its I/O cycle 7 T-states on */
            zx.cpu.af.hi = 0x00;
            u = t + 8;
            if (ferranti) u += D(u);
            expect("IN A,(#FE)", t, RUN(t, 0x8000, "\xDB\xFE"), u + 3 - t);
            zx.cpu.af.hi = 0x00;
            expect("IN A,(#FF)", t, RUN(t, 0x8000, "\xDB\xFF"), 11);
            zx.cpu.af.hi = 0x40;
            u = t + 7;
            if (ferranti) { u += D(u) + 1; u += D(u) + 3; } else u += 4;
            expect("IN A,(#40FE)", t, RUN(t, 0x8000, "\xDB\xFE"), u - t);
            zx.cpu.af.hi = 0x40;
            u = t + 7;
            if (ferranti) for (int i = 0; i < 4; i++) u += D(u) + 1; else u += 4;
            expect("IN A,(#40FF)", t, RUN(t, 0x8000, "\xDB\xFF"), u - t);
            zx.cpu.af.hi = 0x40;
            expect("OUT (#40FF),A", t, RUN(t, 0x8000, "\xD3\xFF"), u - t);
        }
    }
    zx_set_late(false);
}

/* IN A,(#FF) takes the byte in its last T-state */
static void floating(int first, int line)
{
    for (int i = 0; i < 0x1B00; i++) zx.screen[i] = (uint8_t)(i * 7 + (i >> 8) + 1);
    for (int y = 0; y < 192; y += 13) for (int x = -8; x < 140; x++) {
        const int t = first + y * line + x, k = x & 7;
        int want = 0xFF;
        if (x >= 0 && x < 128 && k < 4) {
            const int column = (x >> 3) * 2 + (k >> 1);
            want = k & 1 ? zx.screen[0x1800 + y / 8 * 32 + column]
                         : zx.screen[(y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2 | column];
        }
        zx.cpu.af.hi = 0;
        RUN(t - 10, 0x8000, "\xDB\xFF");
        expect("the floating bus", t, zx.cpu.af.hi, want);
    }
}

int main(void)
{
    static const int ferranti[8] = { 6, 5, 4, 3, 2, 1, 0, 0 };
    static const struct { int model, frame, first, line, bus; } known[] = {
        { ZX_48, 69888, 14335, 224, 14338 }, { ZX_128, 70908, 14361, 228, 14364 }, { ZX_PLUS2, 70908, 14361, 228, 14364 },
    };
    zx.fb = fb;
    for (unsigned i = 0; i < sizeof known / sizeof known[0]; i++) {
        zx_init(known[i].model, rom);
        expect("the frame", 0, (int)zx.frame_t, known[i].frame);
        sweep(known[i].first, known[i].line, ferranti, 128, true);
        floating(known[i].bus, known[i].line);
    }
    /* the +2A and +3: banks 4 to 7, memory only, and one T-state more at a line's end */
    for (int m = ZX_PLUS2A; m <= ZX_PLUS3; m++) {
        static const int amstrad[8] = { 1, 0, 7, 6, 5, 4, 3, 2 };
        zx_init(m, rom);
        expect("the frame", 0, (int)zx.frame_t, 70908);
        sweep(14361, 228, amstrad, 129, false);
    }
    /* no measurements for the SCLD, only that it is a Ferranti ULA's pattern, from Fuse's T-state */
    for (int m = ZX_TC2048; m <= ZX_TC2068; m++) {
        zx_init(m, rom);
        for (int t = 14300; t < 14500; t++) expect("NOP", t, RUN(t, 0x6000, "\0"), 4 + documented(t, 14320, 224, ferranti, 128));
    }
    zx_init(ZX_PENTAGON, rom);
    expect("the frame", 0, (int)zx.frame_t, 71680);
    for (int t = 17000; t < 20000; t++) expect("NOP", t, RUN(t, 0x6000, "\0"), 4);
    /* the article's first example, with its own numbers */
    zx_init(ZX_48, rom);
    zx.cpu.hl.w = 26000;
    expect("example 1", 14335, 14335 + RUN(14335, 25000, "\x77"), 14352);
    zx.cpu.hl.w = 26000;
    expect("example 2", 14335, 14335 + RUN(14335, 40000, "\x77"), 14344);
    printf("%s: %d timings, %d wrong\n", failed ? "FAIL" : "PASS", total, failed);
    return failed != 0;
}
