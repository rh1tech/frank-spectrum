/*
 * frank-spectrum: RZX, out: a game as it is played, for other emulators too
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_RZXREC_H
#define FRANK_RZXREC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* the file, open and empty. cut: it ends where it stands; sync: all of it is on the card */
typedef struct {
    bool (*write)(const void *data, size_t n);
    bool (*seek)(uint32_t at);
    bool (*cut)(void);
    bool (*sync)(void);
} rec_file_t;

bool rec_can(void);                         /* what is plugged in can be in a snapshot that others read */
/* In place of zx_frame() and history_begin() and history_end(): the frame with the snapshot in it. */
bool rec_start(int model, const rec_file_t *file);
bool rec_active(void);
bool rec_stop(void);                        /* false: not all of it could be written */
unsigned rec_frames(void);
/* history.c's */
bool rec_frame(const uint8_t *in, unsigned n, unsigned fetches);
typedef struct { uint32_t size, frames; } rec_place_t;     /* size 0: not in a recording */
rec_place_t rec_place(void);
void rec_back(rec_place_t to);              /* what came after is forgotten */

#endif
