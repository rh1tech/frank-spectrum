/*
 * frank-spectrum: what each machine has of its own: paging, ports, waits and modes
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Everything is done by Z80 code, as a program would. Every bank and every ROM has its
 * number in it, so what is where can be read back.
 */
#include <stdio.h>
#include <string.h>
#include "cartridge.h"
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[262144], more[56 * 16384];
static int failed, total;

static void expect(const char *what, int got, int want)
{
    total++;
    if (got == want) return;
    if (failed++ < 40) printf("%s: %s is %d (#%X), not %d (#%X)\n", zx.model->id, what, got, got, want, want);
}

static void start(int model)
{
    for (int i = 0; i < 32; i++) memset(rom + i * 8192, 0x80 + i, 8192);
    zx_more = more;
    zx_init(model, rom);
    for (unsigned b = 0; b < zx.model->ram_banks; b++) {
        memset(zx_bank(b), (int)b, 8192);
        memset(zx_bank(b) + 8192, (int)b, 8192);
    }
}

/* one instruction at T-state t; how many it takes */
static int run(int t, uint16_t pc, const char *code, int n)
{
    uint8_t old[4];
    int left;
    for (int i = 0; i < n; i++) { old[i] = zx_peek((uint16_t)(pc + i)); zx_poke((uint16_t)(pc + i), (uint8_t)code[i]); }
    zx.cpu.pc.w = pc;
    zx.cpu.state = 0;
    zx.cpu.irq = 0;
    zx.end = t + 1;
    left = z80_core_run(&zx.cpu, 1);
    for (int i = 0; i < n; i++) zx_poke((uint16_t)(pc + i), old[i]);
    return 1 - left;
}

static int now_t = 100;
static void out(uint16_t port, uint8_t v)
{
    zx.cpu.bc.w = port;
    zx.cpu.af.hi = v;
    run(now_t, 0x8000, "\xED\x79", 2);
}
static int in(uint16_t port)
{
    zx.cpu.bc.w = port;
    run(now_t, 0x8000, "\xED\x78", 2);
    return zx.cpu.af.hi;
}
static void at(const char *what, int a0, int a4, int a8, int ac)
{
    char s[80];
    const int want[4] = { a0, a4, a8, ac };
    for (int i = 0; i < 4; i++) for (int j = 0; j < 2; j++) {
        snprintf(s, sizeof s, "%s, at #%X000", what, i * 4 + j * 2);
        expect(s, zx_peek((uint16_t)(i << 14 | j << 13 | 0x1000)), want[i] >= 0x80 ? want[i] + j : want[i]);
    }
}
/* ROM n as start() has marked it */
#define ROM(n) (0x80 + (n) * 2)

static void paging(void)
{
    start(ZX_48);
    at("reset", ROM(0), 5, 2, 0);
    out(0x7FFD, 0x13);
    at("no paging", ROM(0), 5, 2, 0);
    zx.fe = 0x08;
    expect("issue 3, MIC", in(0xFEFE) & 0x40, 0);
    zx.issue2 = true;
    expect("issue 2, MIC", in(0xFEFE) & 0x40, 0x40);
    zx.fe = 0x10;
    zx.issue2 = false;
    expect("issue 3, EAR", in(0xFEFE) & 0x40, 0x40);

    start(ZX_PENTAGON);
    out(0x7FFD, 0xD3);
    at("7FFD = D3", ROM(1), 5, 2, 3);

    start(ZX_PENTAGON512);
    out(0x7FFD, 0xD3);
    at("7FFD = D3", ROM(1), 5, 2, 3 + 24);
    out(0x7FFD, 0x20);
    out(0x7FFD, 0x11);
    at("locked", ROM(0), 5, 2, 0);

    start(ZX_PENTAGON1024);
    out(0x7FFD, 0xF3);
    at("7FFD = F3", ROM(1), 5, 2, 3 + 24 + 32);
    out(0x7FFD, 0x01);
    at("it is not locked", ROM(0), 5, 2, 1);
    out(0xEFF7, 0x18);
    at("EFF7 = 18: RAM below", 0, 5, 2, 1);
    out(0xEFF7, 0x14);
    out(0x7FFD, 0xE2);
    at("as a 128", ROM(0), 5, 2, 2);
    out(0x7FFD, 0x07);
    at("as a 128, locked", ROM(0), 5, 2, 2);

    for (int m = ZX_SCORPION; m <= ZX_SCORPIONTP; m++) {
        start(m);
        at("reset", ROM(0), 5, 2, 0);
        out(0x7FFD, 0x13);
        at("7FFD = 13", ROM(1), 5, 2, 3);
        out(0x1FFD, 0x10);
        at("1FFD = 10", ROM(1), 5, 2, 11);
        out(0x1FFD, 0x02);
        at("1FFD = 2", ROM(2), 5, 2, 3);
        out(0x1FFD, 0x01);
        at("1FFD = 1", 0, 5, 2, 3);
        out(0x7FFD, 0x30);
        out(0x7FFD, 0x05);
        out(0x1FFD, 0x10);
        at("7FFD locked, 1FFD not", ROM(1), 5, 2, 8);
        /* into TR-DOS and out of it */
        run(100, 0x3D00, "", 0);
        at("from #3D00", ROM(3), 5, 2, 8);
        run(100, 0x8000, "\0", 1);
        at("from RAM", ROM(1), 5, 2, 8);
        zx.kempston = 0x15;
        expect("port 1F", in(0x1F) & 0x3F, 0x15);
        /* A12 is looked at by the yellow one only */
        out(0x1FFD, 0);
        out(0x0FFD, 0x10);
        at("0FFD", ROM(1), 5, 2, m == ZX_SCORPION ? 0 : 8);
    }

    start(ZX_SCORPIONTP);
    zx.profrom = true;
    zx_map();
    out(0x1FFD, 2);
    at("ProfROM", ROM(2), 5, 2, 0);
    run(100, 0x8000, "\x3A\x04\x01", 3);
    at("ProfROM, plane 3", ROM(14), 5, 2, 0);
    run(100, 0x8000, "\x3A\x08\x01", 3);
    at("ProfROM, plane 1", ROM(6), 5, 2, 0);

    for (int m = ZX_PLUS2A; m <= ZX_PLUS3; m++) {
        static const int map[4][4] = { { 0, 1, 2, 3 }, { 4, 5, 6, 7 }, { 4, 5, 6, 3 }, { 4, 7, 6, 3 } };
        start(m);
        for (int i = 0; i < 4; i++) {
            out(0x7FFD, (uint8_t)((i << 4 & 0x10) | i));
            out(0x1FFD, (uint8_t)(i << 1 & 4));
            at("ROM", ROM(i), 5, 2, i);
        }
        for (int i = 0; i < 4; i++) {
            out(0x1FFD, (uint8_t)(i * 2 + 1));
            at("special", map[i][0], map[i][1], map[i][2], map[i][3]);
        }
        out(0x1FFD, 0);
        out(0x7FFD, 0x20);
        out(0x1FFD, 1);
        at("both locked", ROM(0), 5, 2, 0);
        zx.fe = 0x18;
        expect("no EAR from the ULA", in(0xFEFE) & 0x40, 0);
        expect("the controller's status", in(0x2FFD), m == ZX_PLUS3 ? 0x80 : 0xFF);
        /* the data port of the AY can be read on these two */
        out(0xFFFD, 2);
        out(0xBFFD, 0x5A);
        expect("BFFD", in(0xBFFD), 0x5A);
    }
}

static void timex(void)
{
    static uint8_t dck[9 + 2 * 8192] = { 0, 0, 0, 0, 0, 2, 3 };
    for (int m = ZX_TC2048; m <= ZX_TC2068; m++) {
        start(m);
        out(0xF4, 0x03);
        expect("HSR", in(0xF4), 3);
        expect("HSR = 3, no cartridge", zx_peek(0x1000) << 8 | zx_peek(0x3000), 0xFFFF);
        expect("and home above", zx_peek(0x5000), 5);
        out(0xF4, 0x01);
        out(0xFF, 0x80);
        expect("DEC", in(0xFF), 0x80);
        expect("the EXROM", zx_peek(0x1000), m == ZX_TC2068 ? ROM(1) : 0xFF);
        expect("and home beside it", zx_peek(0x3000), ROM(0) + 1);
        out(0xF4, 0);
        zx.kempston = 0x11;
        expect("port 1F", in(0x1F), m == ZX_TC2048 ? 0x11 : 0xFF);
        /* the interrupt can be switched off */
        zx_reset();
        memset(zx_ram[2], 0, 16384);
        zx_ram[2][0] = 0x18; zx_ram[2][1] = 0xFE;               /* JR $ */
        for (int off = 0; off < 2; off++) {
            zx.dec = off ? 0x40 : 0;
            zx.cpu.pc.w = 0x8000; zx.cpu.sp.w = 0xFF00; zx.cpu.im = 1; zx.cpu.state = Z80_IFF1 | Z80_IFF2;
            zx.t = 0;
            zx.part = 0;
            zx_frame();
            expect(off ? "no INT" : "INT", zx.cpu.sp.w == 0xFF00, off);
        }
    }
    memset(dck + 9, 0x31, 8192);
    memset(dck + 9 + 8192, 0x32, 8192);
    start(ZX_TC2068);
    expect("the cartridge", cartridge_insert(dck, sizeof dck), 1);
    out(0xF4, 0x70);
    expect("the cartridge's first", zx_peek(0x8800), 0x31);
    expect("its second", zx_peek(0xA800), 0x32);
    expect("nothing", zx_peek(0xC800), 0xFF);
    zx_poke(0x8800, 1);
    zx_poke(0xA800, 2);
    expect("ROM", zx_peek(0x8800), 0x31);
    expect("RAM", zx_peek(0xA800), 2);
}

/* the picture of each of the SCLD's modes, a cell of it */
static void modes(void)
{
    uint8_t *const p = fb + 48 * ZX_STRIDE + 24 + 4;            /* row 0, cell 1 */
    const uint32_t *const wide = (const uint32_t *)(const void *)(fb + ZX_PICTURE) + 48 * 2;
    for (int mode = 0; mode < 7; mode++) {
        if (mode == 3 || mode == 4 || mode == 5) continue;
        start(ZX_TC2048);
        memset(zx_ram[5], 0, 16384);
        memset(zx_ram[2], 0x00, 16384);
        zx_ram[2][0] = 0x18; zx_ram[2][1] = 0xFE;
        zx.cpu.pc.w = 0x8000;
        zx_ram[5][1] = 0xF0;            zx_ram[5][0x1801] = 0x0A;       /* the first screen */
        zx_ram[5][0x2001] = 0x3C;       zx_ram[5][0x3801] = 0x13;       /* the second */
        zx.dec = (uint8_t)(0x40 | mode | (mode == 6 ? 1 << 3 : 0));
        zx_map();
        zx_frame();
        if (mode == 6) {
            expect("512: the bytes", p[0] << 8 | p[1], 0xF03C);
            expect("512: the colours", p[2], 0xE9);
            expect("512: marked", (int)(wide[0] >> 7 & 1), 1);
            expect("512: the border is paper", fb[0], 0xEE);
        } else {
            const uint32_t got = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
            /* mode 2's colours are the second screen's bitmap byte, #3C: ink 4, paper 7 */
            const uint32_t w = mode == 0 ? 0x22221111 : mode == 1 ? 0x22333322 : 0x44447777;
            expect("256: the cell", (int)got, (int)w);
            expect("256: not marked", (int)(wide[0] | wide[1]), 0);
        }
    }
    /* a Pentagon 1024's 16 colours: a byte is an attribute without its flash, two pixels wide */
    start(ZX_PENTAGON1024);
    memset(zx_ram[4], 0, 16384);
    memset(zx_ram[5], 0, 16384);
    zx_ram[2][0] = 0x18; zx_ram[2][1] = 0xFE;
    zx.cpu.pc.w = 0x8000;
    zx_ram[4][1] = 0x0A;                                        /* left 2, right 1 */
    zx_ram[5][1] = 0x47;                                        /* left 15, right 0 */
    zx_ram[4][0x2001] = 0xB8;                                   /* left 0, right 15 */
    zx_ram[5][0x2001] = 0x1C;                                   /* left 4, right 3 */
    zx.eff7 = 0x11;
    zx_map();
    zx_frame();
    expect("16 colours", p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3], 0x21F00F43);
}

static void speed(void)
{
    /* the yellow board: from an odd T-state an opcode in RAM takes one more, in ROM not */
    start(ZX_SCORPION);
    for (int t = 1000; t < 1010; t++) {
        expect("NOP in RAM", run(t, 0x8000, "\0", 1), 4 + (t & 1));
        memset(rom, 0, 16384);
        expect("NOP in ROM", run(t, 0x0000, "", 0), 4);
        expect("LD IX,nn: two fetches", run(t, 0x8000, "\xDD\x21\0\0", 4), 14 + (t & 1));
    }
    /* NOPs for a frame: at 7 MHz a Pentagon 1024 does twice as many */
    for (int m = ZX_PENTAGON1024; m <= ZX_SCORPIONTP; m++) {
        uint32_t count[2];
        for (int fast = 0; fast < 2; fast++) {
            start(m);
            for (int b = 0; b < 16; b++) memset(zx_bank((unsigned)b), 0, 16384);
            memset(rom, 0, sizeof rom);
            zx.dec = 0x40;                      /* no INT here */
            zx.cpu.pc.w = 0x8000;
            if (m == ZX_PENTAGON1024) out(0xEFF7, fast ? 0 : 0x10);
            else if (fast) in(0x7FFD);
            else in(0x1FFD);
            zx.cpu.pc.w = 0x8000;
            zx_ram[2][0] = 0x23; zx_ram[2][1] = 0xC3; zx_ram[2][2] = 0; zx_ram[2][3] = 0x80;    /* INC HL: JP $-1 */
            zx.cpu.hl.w = 0;
            zx.t = zx.part = 0;
            zx_frame();
            count[fast] = zx.cpu.hl.w;
        }
        if (m == ZX_PENTAGON1024) {
            expect("loops at 3.5 MHz", (int)count[0], 71680 / 16 );
            expect("loops at 7 MHz", (int)count[1], 71680 / 8);
        } else if (m == ZX_SCORPIONTP) {
            expect("loops at 3.5 MHz", (int)count[0], 70784 / 16);
            /* no measurement to hold it against: more than 3.5 MHz and less than 7 */
            expect("turbo with waits", count[1] > count[0] * 5 / 4 && count[1] < count[0] * 2, 1);
            printf("scorpiontp: %u loops a frame at 3.5 MHz, %u at 7\n", (unsigned)count[0], (unsigned)count[1]);
        }
    }
    /* it begins and ends where the OUT is: 12 T-states of it at 3.5 MHz, then 7, or the other way round */
    for (int on = 0; on < 2; on++) {
        static const uint8_t loop[6] = { 0xED, 0x79, 0x23, 0xC3, 0x02, 0x80 };
        start(ZX_PENTAGON1024);
        memcpy(zx_ram[2], loop, sizeof loop);
        zx.eff7 = on ? 0x10 : 0;
        zx.fast = zx.turbo = !on;
        zx_map();
        zx.dec = 0x40;
        zx.cpu.pc.w = 0x8000;
        zx.cpu.bc.w = 0xEFF7;
        zx.cpu.af.hi = on ? 0 : 0x10;
        zx.cpu.hl.w = 0;
        zx_frame();
        expect(on ? "loops, turbo from the start on" : "loops, turbo until the start", zx.cpu.hl.w,
               on ? (71680 - 11) / 8 + 1 : (71680 - 6) / 16 + 1);
    }
}

/* the +3's bus: the ULA's bytes with bit 0 set, held until the next, or a byte of the CPU's */
static void bus(void)
{
    start(ZX_PLUS3);
    for (int i = 0; i < 0x1B00; i++) zx_ram[5][i] = (uint8_t)(i < 0x1800 ? 0x10 + (i & 31) * 2 : 0x80 + (i & 31) * 2);
    for (int x = 0; x < 132; x++) {
        const int k = x & 7, column = (x >> 3) * 2 + (k > 1), t = 14367 + 40 * 228 + x;
        int want = (k & 1) || k > 3 ? 0x81 + column * 2 : 0x11 + column * 2;
        if (x == 128) want = 0x11;              /* the next row's first bitmap byte, for a T-state */
        if (x > 128) want = 0x81 + 31 * 2;
        if (x == 128) zx_ram[5][((40 & 0xC0) << 5 | (40 & 7) << 8 | (40 & 0x38) << 2) + 32] = 0x10;
        zx.bus_t = 0;
        zx.cpu.af.hi = 0x0F;
        run(t - 10, 0x8000, "\xDB\xFD", 2);
        expect("the bus", zx.cpu.af.hi, want);
    }
    now_t = 100;
    expect("a port without it", in(0x1FFD), 0xFF);
    out(0x7FFD, 0x20);
    expect("paging locked", in(0x0FFD), 0xFF);
}

int main(void)
{
    zx.fb = fb;
    paging();
    timex();
    modes();
    speed();
    bus();
    printf("%s: %d checks, %d wrong\n", failed ? "FAIL" : "PASS", total, failed);
    return failed != 0;
}
