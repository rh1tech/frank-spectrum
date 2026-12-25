/*
 * frank-spectrum: where the beam is, and what the frame has done so far, over its picture
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_BEAM_H
#define FRANK_BEAM_H

#include <stdint.h>

/* fb: a finished picture without Gigascreen, turned grey; trace: zx.trace; now: the T-state. Each two pixels are one. */
void beam_draw(uint8_t *fb, const uint8_t *trace, int now);
int beam_colour(int what);                  /* of a TRACE_*; 0 to 15 */
void beam_count(const uint8_t *trace, unsigned n[8]);   /* T-states of each TRACE_* */

#endif
