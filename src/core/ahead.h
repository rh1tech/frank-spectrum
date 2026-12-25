/*
 * frank-spectrum: a frame that has not been yet: with the keys as they are now, shown, and then undone. So a program that
 * answers a key a frame later answers at once.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_AHEAD_H
#define FRANK_AHEAD_H

#include <stdbool.h>
#include <stdint.h>

enum { AHEAD_ROOM = 8 * 16384 + 2048 };
bool ahead_can(void);               /* what is plugged in can be undone */
/* The next frame's picture into zx.fb; everything else is as it was. room: AHEAD_ROOM bytes on a multiple of 8, of any memory. */
void ahead_frame(uint8_t *room);
int ahead_pages(void);              /* of 256 bytes, that the last one had to put back */

#endif
