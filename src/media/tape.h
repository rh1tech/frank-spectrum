/*
 * frank-spectrum: the tape, as levels at the EAR input
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_TAPE_H
#define FRANK_TAPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* a TAP, TZX, PZX or CSW image, told by what is in it; it stays the caller's and has to stay there */
bool tape_insert(const uint8_t *data, size_t size);
void tape_eject(void);
void tape_play(bool on);
bool tape_playing(void);
void tape_rewind(void);

int tape_at(void);                  /* the block that plays, or would, in tapefile.h's list; -1: none */
void tape_seek(int block);

/*
 * Fast loading, off by default; call after every frame. A block that the ROM's
 * LD-BYTES waits for is put into memory at once, and the tape stands still while
 * nothing listens to it. True: something is loading, do not wait for the display.
 */
bool tape_fast_frame(void);

/*
 * SAVE: call after every frame. When the ROM's SA-BYTES has begun with a block's pilot, that
 * block, as a TAP has it (flag, data, parity; the two bytes of its length first), goes to put().
 * fast: the ROM then thinks it is saved. True: it was one.
 */
bool tape_save_frame(bool fast, bool (*put)(const uint8_t *data, size_t size));

#endif
