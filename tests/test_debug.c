/*
 * frank-spectrum: the debugger: its text, and that a frame in single steps is the same frame
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "debug.h"
#include "disasm.h"
#include "zx.h"

static int bad, checks;
static void check(bool ok, const char *what) { checks++; if (!ok) { bad++; printf("FAIL: %s\n", what); } }

static uint8_t code[8];
static uint8_t peek(uint16_t a) { return code[a & 7]; }

static void is(const char *hex, const char *want)
{
    char out[24], what[96];
    int n = 0, k;
    unsigned v;
    memset(code, 0, sizeof code);
    for (const char *p = hex; sscanf(p, "%2x", &v) == 1; p += 2) code[n++] = (uint8_t)v;
    k = disasm(out, 0x8000, peek);
    snprintf(what, sizeof what, "%s: %s, %d bytes; wanted %s, %d", hex, out, k, want, n);
    check(!strcmp(out, want) && k == n, what);
}

static uint8_t fb[ZX_FB] __attribute__((aligned(4)));
static uint32_t hash(void)
{
    uint32_t h = 2166136261u;
    const uint8_t *const p[] = { fb, zx_ram[0] };
    const size_t n[] = { ZX_PICTURE, sizeof zx_ram };
    for (int k = 0; k < 2; k++) for (size_t i = 0; i < n[k]; i++) h = (h ^ p[k][i]) * 16777619u;
    return h ^ zx.cpu.pc.w ^ (uint32_t)zx.t << 16 ^ zx.cpu.r;
}

static uint32_t run(int model, const uint8_t *rom, bool steps)
{
    memset(zx_ram, 0, sizeof zx_ram);
    zx.fb = fb;
    zx_init(model, rom);
    memset(zx.keys, 0x1F, sizeof zx.keys);
    for (int i = 0; i < 200; i++) {
        if (!steps) zx_frame();
        else {
            zx_part_begin();
            while (!zx_part_done()) zx_part_one();
            zx_part_end();
        }
    }
    return hash();
}

int main(void)
{
    static const struct { int model; const char *rom; size_t size; } them[] = { { ZX_48, "roms/48.rom", 16384 }, { ZX_128, "roms/128.rom", 32768 }, { ZX_PLUS3, "roms/plus3.rom", 65536 } };
    is("00", "NOP"); is("013412", "LD BC,#1234"); is("10FE", "DJNZ #8000"); is("18FE", "JR #8000"); is("2005", "JR NZ,#8007");
    is("08", "EX AF,AF'"); is("22CDAB", "LD (#ABCD),HL"); is("3A0040", "LD A,(#4000)"); is("36FF", "LD (HL),#FF"); is("76", "HALT");
    is("46", "LD B,(HL)"); is("96", "SUB (HL)"); is("C3CF02", "JP #02CF"); is("D3FE", "OUT (#FE),A"); is("DBFE", "IN A,(#FE)"); is("F7", "RST #30");
    is("FA0080", "JP M,#8000"); is("CDBF02", "CALL #02BF"); is("E9", "JP (HL)"); is("CB46", "BIT 0,(HL)"); is("CB3F", "SRL A"); is("CBFF", "SET 7,A");
    is("ED52", "SBC HL,DE"); is("ED4B3412", "LD BC,(#1234)"); is("EDB0", "LDIR"); is("ED5E", "IM 2"); is("ED57", "LD A,I"); is("ED78", "IN A,(C)");
    is("ED71", "OUT (C),0"); is("ED4D", "RETI"); is("EDBB", "OTDR"); is("DD7E05", "LD A,(IX+#05)"); is("FD36FB12", "LD (IY-#05),#12"); is("DD66FF", "LD H,(IX-#01)");
    is("DD7C", "LD A,IXH"); is("DD8605", "ADD A,(IX+#05)"); is("FDCB017E", "BIT 7,(IY+#01)"); is("DDCB0106", "RLC (IX+#01)"); is("DDCB0100", "RLC (IX+#01),B");
    is("DD210080", "LD IX,#8000"); is("DDE9", "JP (IX)"); is("DDEB", "EX DE,HL"); is("DDE3", "EX (SP),IX"); is("DD29", "ADD IX,IX"); is("DD00", "NOP");
    { char out[24]; code[0] = code[1] = 0xDD; check(disasm(out, 0x8000, peek) == 1 && !strcmp(out, "DEFB #DD"), "a prefix before a prefix"); }

    for (int i = 0; i < 3; i++) {
        FILE *const f = fopen(them[i].rom, "rb");
        uint8_t *const rom = malloc(them[i].size);
        uint32_t a, b;
        if (!f || fread(rom, 1, them[i].size, f) != them[i].size) { printf("no %s\n", them[i].rom); return 1; }
        fclose(f);
        a = run(them[i].model, rom, false);
        b = run(them[i].model, rom, true);
        check(a == b, "a frame in single steps is another one");
        if (them[i].model == ZX_48) {
            char rows[DEBUG_ROWS][DEBUG_COLUMNS + 1];
            uint16_t sp;
            debug_toggle(0x02BF);
            debug_go(DEBUG_GO);
            check(!debug_frame() && zx.cpu.pc.w == 0x02BF, "a breakpoint");
            sp = zx.cpu.sp.w;
            debug_go(DEBUG_OVER);
            check(!debug_frame() && zx.cpu.pc.w == 0x02C2 && zx.cpu.sp.w == sp, "over a CALL");
            debug_go(DEBUG_STEP);
            check(!debug_frame() && zx.cpu.pc.w != 0x02C2, "a step");
            debug_text(rows, 0x0000);
            check(strstr(rows[19], "0000 F3 AF 11 FF FF C3 CB 11") != NULL, "memory");
            debug_toggle(0x02BF);
            check(!debug_breaks, "no breakpoint any more");
            debug_go(DEBUG_FRAME);
            while (debug_frame()) { }
            debug_go(DEBUG_GO);
            check(debug_wanted(), "half a frame is left");
            debug_frame();
            check(!debug_wanted(), "and then none");
        }
        free(rom);
    }
    printf("%s: debugger, %d checks, %d wrong\n", bad ? "FAIL" : "PASS", checks, bad);
    return bad != 0;
}
