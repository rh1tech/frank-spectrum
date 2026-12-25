/*
 * frank-spectrum: Z80 machine code as text (see disasm.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * An opcode is xx yyy zzz, and yyy is pp q.
 */
#include <stdio.h>
#include <string.h>
#include "disasm.h"

static const char *const r8[] = { "B", "C", "D", "E", "H", "L", "(HL)", "A" };
static const char *const r16[] = { "BC", "DE", "HL", "SP" };
static const char *const cc[] = { "NZ", "Z", "NC", "C", "PO", "PE", "P", "M" };
static const char *const alu[] = { "ADD A,", "ADC A,", "SUB ", "SBC A,", "AND ", "XOR ", "OR ", "CP " };
static const char *const rot[] = { "RLC", "RRC", "RL", "RR", "SLA", "SRA", "SLL", "SRL" };

static uint8_t (*get)(uint16_t);
static uint16_t at;
static const char *index_reg;           /* "IX", "IY" or NULL */
static char mem[12];                    /* "(IX+#12)" */

static uint8_t byte(void) { return get(at++); }
static uint16_t word(void) { const uint8_t low = byte(); return (uint16_t)(low | byte() << 8); }

/* (HL) with a prefix has its displacement right after the opcode */
static void place(void)
{
    const int8_t d = (int8_t)byte();
    snprintf(mem, sizeof mem, "(%s%c#%02X)", index_reg, d < 0 ? '-' : '+', d < 0 ? -d : d);
}

/* the prefix turns H and L into halves of IX, but not beside an (IX+d) */
static const char *reg(int i, bool halves)
{
    static const char *const half[2][2] = { { "IXH", "IXL" }, { "IYH", "IYL" } };
    if (index_reg && i == 6) return mem;
    if (index_reg && halves && (i == 4 || i == 5)) return half[index_reg[1] == 'Y'][i - 4];
    return r8[i];
}

static const char *pair(int p) { return p == 2 && index_reg ? index_reg : r16[p]; }

static void ed(char *o, size_t n)
{
    static const char *const im[] = { "0", "0", "1", "2", "0", "0", "1", "2" };
    static const char *const last[] = { "LD I,A", "LD R,A", "LD A,I", "LD A,R", "RRD", "RLD", "NOP", "NOP" };
    static const char *const block[4][4] = { { "LDI", "CPI", "INI", "OUTI" }, { "LDD", "CPD", "IND", "OUTD" },
                                             { "LDIR", "CPIR", "INIR", "OTIR" }, { "LDDR", "CPDR", "INDR", "OTDR" } };
    const uint8_t op = byte();
    const int x = op >> 6, y = op >> 3 & 7, z = op & 7, p = y >> 1;
    if (x == 2 && z < 4 && y >= 4) { snprintf(o, n, "%s", block[y - 4][z]); return; }
    if (x != 1) { snprintf(o, n, "DEFB #ED,#%02X", op); return; }
    switch (z) {
    case 0: snprintf(o, n, y == 6 ? "IN F,(C)" : "IN %s,(C)", r8[y]); break;
    case 1: snprintf(o, n, "OUT (C),%s", y == 6 ? "0" : r8[y]); break;
    case 2: snprintf(o, n, "%s HL,%s", y & 1 ? "ADC" : "SBC", r16[p]); break;
    case 3:
        if (y & 1) snprintf(o, n, "LD %s,(#%04X)", r16[p], word());
        else snprintf(o, n, "LD (#%04X),%s", word(), r16[p]);
        break;
    case 4: snprintf(o, n, "NEG"); break;
    case 5: snprintf(o, n, y == 1 ? "RETI" : "RETN"); break;
    case 6: snprintf(o, n, "IM %s", im[y]); break;
    default: snprintf(o, n, "%s", last[y]); break;
    }
}

static void cb(char *o, size_t n)
{
    static const char *const names[] = { "", "BIT", "RES", "SET" };
    uint8_t op;
    int x, y, z;
    char to[6] = "";
    if (index_reg) place();
    op = byte();
    x = op >> 6; y = op >> 3 & 7; z = op & 7;
    if (index_reg && z != 6 && x != 1) snprintf(to, sizeof to, ",%s", r8[z]);     /* and there as well */
    if (!x) snprintf(o, n, "%s %s%s", rot[y], index_reg ? mem : r8[z], to);
    else snprintf(o, n, "%s %d,%s%s", names[x], y, index_reg ? mem : r8[z], to);
}

static void low(char *o, size_t n, int y, int z)
{
    static const char *const one[] = { "RLCA", "RRCA", "RLA", "RRA", "DAA", "CPL", "SCF", "CCF" };
    const int p = y >> 1;
    switch (z) {
    case 0:
        if (y < 2) snprintf(o, n, y ? "EX AF,AF'" : "NOP");
        else {
            const int8_t d = (int8_t)byte();
            const unsigned to = (uint16_t)(at + d);
            if (y == 2) snprintf(o, n, "DJNZ #%04X", to);
            else if (y == 3) snprintf(o, n, "JR #%04X", to);
            else snprintf(o, n, "JR %s,#%04X", cc[y - 4], to);
        }
        break;
    case 1:
        if (y & 1) snprintf(o, n, "ADD %s,%s", pair(2), pair(p));
        else snprintf(o, n, "LD %s,#%04X", pair(p), word());
        break;
    case 2:
        if (y < 4) snprintf(o, n, y & 1 ? "LD A,(%s)" : "LD (%s),A", r16[p]);
        else if (y == 4) snprintf(o, n, "LD (#%04X),%s", word(), pair(2));
        else if (y == 5) snprintf(o, n, "LD %s,(#%04X)", pair(2), word());
        else snprintf(o, n, y == 6 ? "LD (#%04X),A" : "LD A,(#%04X)", word());
        break;
    case 3: snprintf(o, n, "%s %s", y & 1 ? "DEC" : "INC", pair(p)); break;
    case 4: case 5:
        if (index_reg && y == 6) place();
        snprintf(o, n, "%s %s", z == 4 ? "INC" : "DEC", reg(y, true));
        break;
    case 6:
        if (index_reg && y == 6) place();
        snprintf(o, n, "LD %s,#%02X", reg(y, true), byte());
        break;
    default: snprintf(o, n, "%s", one[y]); break;
    }
}

static void high(char *o, size_t n, int y, int z)
{
    const int p = y >> 1;
    switch (z) {
    case 0: snprintf(o, n, "RET %s", cc[y]); break;
    case 1:
        if (!(y & 1)) snprintf(o, n, "POP %s", p == 3 ? "AF" : pair(p));
        else if (p == 0) snprintf(o, n, "RET");
        else if (p == 1) snprintf(o, n, "EXX");
        else if (p == 2) snprintf(o, n, "JP (%s)", pair(2));
        else snprintf(o, n, "LD SP,%s", pair(2));
        break;
    case 2: snprintf(o, n, "JP %s,#%04X", cc[y], word()); break;
    case 3:
        if (y == 0) snprintf(o, n, "JP #%04X", word());
        else if (y == 2) snprintf(o, n, "OUT (#%02X),A", byte());
        else if (y == 3) snprintf(o, n, "IN A,(#%02X)", byte());
        else if (y == 4) snprintf(o, n, "EX (SP),%s", pair(2));
        else snprintf(o, n, "%s", y == 5 ? "EX DE,HL" : y == 6 ? "DI" : "EI");
        break;
    case 4: snprintf(o, n, "CALL %s,#%04X", cc[y], word()); break;
    case 5:
        if (!(y & 1)) snprintf(o, n, "PUSH %s", p == 3 ? "AF" : pair(p));
        else snprintf(o, n, "CALL #%04X", word());
        break;
    case 6: snprintf(o, n, "%s#%02X", alu[y], byte()); break;
    default: snprintf(o, n, "RST #%02X", y * 8); break;
    }
}

int disasm(char out[24], uint16_t pc, uint8_t (*peek)(uint16_t))
{
    enum { N = 24 };
    uint8_t op;
    int x, y, z;

    get = peek;
    at = pc;
    index_reg = NULL;
    op = byte();
    if (op == 0xDD || op == 0xFD) {
        const uint8_t next = peek(at);
        /* a prefix that does nothing is one by itself */
        if (next == 0xDD || next == 0xFD || next == 0xED) { snprintf(out, N, "DEFB #%02X", op); return 1; }
        index_reg = op == 0xDD ? "IX" : "IY";
        op = byte();
    }
    x = op >> 6; y = op >> 3 & 7; z = op & 7;
    if (op == 0xED) ed(out, N);
    else if (op == 0xCB) cb(out, N);
    else if (op == 0x76) snprintf(out, N, "HALT");
    else if (x == 0) low(out, N, y, z);
    else if (x == 3) high(out, N, y, z);
    else {
        const bool there = y == 6 || z == 6;
        if (index_reg && (z == 6 || (x == 1 && y == 6))) place();
        if (x == 1) snprintf(out, N, "LD %s,%s", reg(y, !there), reg(z, !there));
        else snprintf(out, N, "%s%s", alu[y], reg(z, true));
    }
    return (uint16_t)(at - pc);
}
