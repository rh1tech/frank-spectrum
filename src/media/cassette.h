/*
 * frank-spectrum: a real recorder at the board's tape input
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The machine does a frame's work in a part of a frame's time and then waits: so its T-states are not the wall's. Each
 * change of the input is kept with its time, and the machine hears it a little later, at the T-state that belongs to it.
 */
#ifndef FRANK_CASSETTE_H
#define FRANK_CASSETTE_H

#include <stdbool.h>
#include <stdint.h>

void cassette_edge(uint32_t us, bool level);    /* from an interrupt: the input has changed */
void cassette_frame(uint32_t us);               /* a frame begins, at that time */
int cassette_ear(int t);                        /* zx.ear */
unsigned cassette_edges(void);                  /* since the start */

#endif
