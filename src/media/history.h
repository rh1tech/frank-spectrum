/*
 * frank-spectrum: the last minute: a state every two seconds, and in between every IN. A machine that is given the
 * same INs does the same: so any instruction of it can be gone back to.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_HISTORY_H
#define FRANK_HISTORY_H

#include <stdbool.h>
#include <stdint.h>

enum { HISTORY_FRAME = 16384, HISTORY_MARKS = 24, HISTORY_EVERY = 100 };
bool history_keep(bool on);                 /* false: no memory for it */
bool history_can(void);                     /* what is plugged in lets it go to any instruction, not only to a state */
/* around every frame, whoever runs it */
void history_begin(void);
void history_end(void);
void history_tick(int model);               /* between two frames: a state if it is time */
void history_hole(void);                    /* the machine was changed from outside: only history_undo() goes past that, and a recording ends */
void history_forget(void);                  /* it is another one now */
bool history_debug_frame(void);             /* debug_frame() with all of this */
int history_marks(void);

bool history_undo(void);                    /* to the last state, and that one is gone */
/* From where the debugger stands. False: it does not go so far back. Then debug_part() says whether it is in a frame. */
bool history_step(void);
bool history_frame(void);                   /* to the start of this frame, or if it is there of the one before */
/* back to the last write to at[0], or (fetch) to the last time that it stood at one of them; tick: false gives up */
bool history_find(const uint16_t *at, int n, bool fetch, bool (*tick)(void));
/* this frame again up to here, each T-state's TRACE_* into trace; at a frame's start the one before */
bool history_trace(uint8_t *trace);

#endif
