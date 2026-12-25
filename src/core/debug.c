/*
 * frank-spectrum: the debugger (see debug.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>
#include "debug.h"
#include "disasm.h"
#include "zx.h"

uint16_t debug_break[DEBUG_BREAKS];
int debug_breaks;
static int how;
static uint16_t until, sp;                  /* DEBUG_OVER: to there, not deeper than this */
static bool begun;                          /* a frame is half done */
static bool leave;                          /* the instruction it stands at has been shown */

bool debug_toggle(uint16_t a)
{
    for (int i = 0; i < debug_breaks; i++) if (debug_break[i] == a) {
        debug_break[i] = debug_break[--debug_breaks];
        return false;
    }
    if (debug_breaks == DEBUG_BREAKS) return false;
    debug_break[debug_breaks++] = a;
    return true;
}

void debug_go(int what)
{
    const uint16_t pc = zx.cpu.pc.w;
    const uint8_t op = zx_peek(pc), next = zx_peek((uint16_t)(pc + 1));
    char text[24];
    how = what;
    sp = zx.cpu.sp.w;
    leave = true;
    if (what != DEBUG_OVER) return;
    until = (uint16_t)(pc + disasm(text, pc, zx_peek));
    /* only what comes back by itself: CALL, RST, DJNZ, HALT and the repeating ones */
    if (!(op == 0xCD || (op & 0xC7) == 0xC4 || (op & 0xC7) == 0xC7 || op == 0x10 || op == 0x76 || (op == 0xED && (next & 0xF4) == 0xB0))) how = DEBUG_STEP;
}

bool debug_wanted(void) { return begun || debug_breaks || how != DEBUG_GO; }

bool debug_part(void) { return begun; }
void debug_at(bool part) { begun = part; leave = false; how = DEBUG_GO; }

void debug_drop(void) { begun = leave = false; how = DEBUG_GO; }

static bool here(void)
{
    const uint16_t pc = zx.cpu.pc.w;
    if (leave) { leave = false; return false; }
    for (int i = 0; i < debug_breaks; i++) if (debug_break[i] == pc) return true;
    switch (how) {
    case DEBUG_STEP: return true;
    case DEBUG_OVER: return pc == until && zx.cpu.sp.w >= sp;
    case DEBUG_OUT: return (uint16_t)(zx.cpu.sp.w - sp) - 1u < 0x4000;     /* its return address is off the stack */
    default: return false;
    }
}

bool debug_frame(void)
{
    if (!begun) { zx_part_begin(); begun = true; }
    while (!zx_part_done()) {
        if (here()) {
            how = DEBUG_GO;
            ula_run(zx.t);
            return false;
        }
        zx_part_one();
    }
    zx_part_end();
    begun = false;
    if (how == DEBUG_FRAME) { how = DEBUG_STEP; leave = false; }
    return true;
}

/* ---- what it shows ---- */

void debug_text(char row[DEBUG_ROWS][DEBUG_COLUMNS + 1], uint16_t memory)
{
    enum { CODE = 6, LINES = 12, MEMORY = CODE + LINES + 1 };
    const z80_t *const c = &zx.cpu;
    const uint8_t f = c->af.lo;
    const int t = zx.t;
    uint16_t pc = c->pc.w;

    for (int i = 0; i < DEBUG_ROWS; i++) row[i][0] = 0;
#define ROW(i, ...) snprintf(row[i], DEBUG_COLUMNS + 1, __VA_ARGS__)
    ROW(0, "%-8.8s T %5d  line %3d + %3d", zx.model->id, t, t / zx.model->line_t, t % zx.model->line_t);
    ROW(1, "AF %04X  BC %04X  DE %04X  HL %04X", c->af.w, c->bc.w, c->de.w, c->hl.w);
    ROW(2, "AF'%04X  BC'%04X  DE'%04X  HL'%04X", c->af_alt.w, c->bc_alt.w, c->de_alt.w, c->hl_alt.w);
    ROW(3, "IX %04X  IY %04X  SP %04X  PC %04X", c->ix.w, c->iy.w, c->sp.w, pc);
    ROW(4, "IR %02X%02X  IM %d %s  %c%c%c%c%c%c%c%c  %s%s", c->i, c->r, c->im, c->state & Z80_IFF1 ? "EI" : "DI",
        f & 0x80 ? 'S' : '-', f & 0x40 ? 'Z' : '-', f & 0x20 ? '5' : '-', f & 0x10 ? 'H' : '-', f & 8 ? '3' : '-', f & 4 ? 'P' : '-', f & 2 ? 'N' : '-',
        f & 1 ? 'C' : '-', zx.model->paged ? "7FFD " : "", "");
    if (zx.model->paged) snprintf(row[4] + strlen(row[4]), DEBUG_COLUMNS + 1 - strlen(row[4]), "%02X", zx.p7ffd);
    for (int i = 0; i < LINES; i++) {
        char text[24], bytes[9] = "";
        const uint16_t sp_at = (uint16_t)(c->sp.w + i * 2);
        const int n = disasm(text, pc, zx_peek);
        bool stop = false;
        for (int k = 0; k < debug_breaks; k++) stop |= debug_break[k] == pc;
        for (int k = 0; k < n && k < 4; k++) snprintf(bytes + k * 2, 3, "%02X", zx_peek((uint16_t)(pc + k)));
        ROW(CODE + i, "%c%04X %-8s %-17.17s %02X%02X", stop ? '*' : !i ? '>' : ' ', pc, bytes, text,
            zx_peek((uint16_t)(sp_at + 1)), zx_peek(sp_at));
        pc = (uint16_t)(pc + n);
    }
    for (int i = 0; i < 6; i++) {
        const uint16_t a = (uint16_t)(memory + i * 8);
        char ascii[9] = "", hex[25] = "";
        for (int k = 0; k < 8; k++) {
            const uint8_t v = zx_peek((uint16_t)(a + k));
            snprintf(hex + k * 3, 4, "%02X ", v);
            ascii[k] = (v & 127) >= 32 && (v & 127) < 127 ? (char)(v & 127) : '.';
        }
        ROW(MEMORY + i, "%04X %s%s", a, hex, ascii);
    }
#undef ROW
}
