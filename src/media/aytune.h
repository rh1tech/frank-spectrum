/*
 * frank-spectrum: music as AY files (ZXAYEMUL): a tune's own Z80 code and its data
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_AYTUNE_H
#define FRANK_AYTUNE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The file stays the caller's and has to stay there. memory: 32 KB the machine then has
 * in the ROM's place. font: 768 bytes, as in the 48K's ROM. Takes the machine over. */
bool aytune_open(const uint8_t *data, size_t size, uint8_t *memory, const uint8_t *font);
void aytune_close(void);
bool aytune_active(void);
int  aytune_songs(void);
void aytune_song(int n);            /* from 0 */
/* after each zx_frame(): what is shown, the end of a song, the keys (SPACE or N next, P back) */
void aytune_frame(void);

#endif
