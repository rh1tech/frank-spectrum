/*
 * frank-spectrum: the ZX Printer (see printer.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Two styluses on a belt: there is always one on the paper for 256 dots, or just coming to it. OUT: bit 7 burns, bit 2
 * stops the motor, bit 1 is its slow speed. IN: bit 7, a stylus has come to the paper's edge; bit 6, 0: it is there;
 * bit 0, the next dot; both stay until the next OUT.
 */
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "printer.h"
#include "zx.h"

enum { MARGIN = 64, LINE = 256 + MARGIN, FAST = 440, SLOW = 880 };      /* dots; T-states a dot */

static uint8_t *paper;
static int lines, dot;                  /* dot: of the line, from the margin before the paper */
static bool on, slow, burns, edge, step;
static uint64_t since;                  /* when the belt was at dot */

static uint64_t clock_at(int t) { return (uint64_t)zx.frames * zx.frame_t + (unsigned)(t < 0 ? 0 : t); }

static void mark(void)
{
    if (burns && dot >= MARGIN && lines < PRINTER_LINES) paper[lines * 32 + (dot - MARGIN) / 8] |= (uint8_t)(0x80 >> (dot & 7));
}

/* the belt to where it is by now, dot by dot */
static void move(int t)
{
    const uint64_t now = clock_at(t);
    const unsigned period = slow ? SLOW : FAST;
    if (!on) return;
    while (now - since >= period) {
        since += period;
        if (++dot == LINE) { dot = 0; if (lines < PRINTER_LINES) lines++; }
        if (dot == MARGIN) edge = true;
        if (dot >= MARGIN) step = true;
        mark();
    }
}

void printer_reset(void) { on = burns = edge = step = false; dot = 0; }

void printer_out(int t, uint8_t v)
{
    if (!paper) {
        if (!(paper = disk_malloc(PRINTER_LINES * 32))) return;
        memset(paper, 0, PRINTER_LINES * 32);
    }
    move(t);
    if (v & 4) {
        if (on && dot > MARGIN && lines < PRINTER_LINES) lines++;
        on = false;
        dot = 0;
    } else if (!on) {
        on = true;
        dot = 0;
        since = clock_at(t);
    }
    slow = v & 2;
    burns = v & 0x80;
    edge = step = false;
    if (on) mark();
}

uint8_t printer_in(int t)
{
    move(t);
    return (uint8_t)(0x3E | edge << 7 | step);
}

const uint8_t *printer_paper(int *n) { *n = lines; return paper; }
bool printer_busy(void) { return on; }
void printer_tear(void) { if (paper) memset(paper, 0, PRINTER_LINES * 32); lines = 0; }
