/*
 * frank-spectrum: the debugger: the machine an instruction at a time, and what it looks like in between
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_DEBUG_H
#define FRANK_DEBUG_H

#include <stdbool.h>
#include <stdint.h>

enum { DEBUG_BREAKS = 8, DEBUG_ROWS = 28, DEBUG_COLUMNS = 40 };
extern uint16_t debug_break[DEBUG_BREAKS];
extern int debug_breaks;
bool debug_toggle(uint16_t address);        /* true: there is a breakpoint now */

/* what debug_frame() stops for besides them */
enum { DEBUG_GO, DEBUG_STEP, DEBUG_OVER, DEBUG_OUT, DEBUG_FRAME };
void debug_go(int how);
bool debug_wanted(void);                    /* debug_frame() is needed: a breakpoint, a step, or half a frame to end */
/* the rest of the frame, as zx_frame() would do it; false: stopped before the instruction at PC, the ULA is drawn to there */
bool debug_frame(void);

/* a frame is half done; and it is, or is not, by somebody else's work (media/history.c) */
bool debug_part(void);
void debug_at(bool part);

void debug_drop(void);                      /* another machine is there: no half frame, no step; breakpoints stay */

/* a screen of it: registers, code from PC, the stack, memory from `memory` on */
void debug_text(char rows[DEBUG_ROWS][DEBUG_COLUMNS + 1], uint16_t memory);

#endif
