/*
 * frank-spectrum: RZX, somebody's game recorded: a snapshot, and what every IN gave
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_RZX_H
#define FRANK_RZX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* the file, from malloc() or disk_malloc(): it is this one's from here on, whatever comes back */
bool rzx_open(uint8_t *data, size_t size);
void rzx_close(void);
bool rzx_active(void);

/* The snapshot it begins with. RZX_BESIDE: that is a file of its own, called name; RZX_NONE: nothing is said about one. */
enum { RZX_BROKEN = -1, RZX_NONE, RZX_INSIDE, RZX_BESIDE };
int rzx_snapshot(char name[64], const uint8_t **data, size_t *size);
/* the snapshot is in the machine: rzx_frame() instead of zx_frame() from here on, until it does not say RZX_PLAYS */
bool rzx_start(void);
enum { RZX_PLAYS, RZX_END, RZX_LOST };      /* lost: the program did something else than in the recording */
int rzx_frame(void);
unsigned rzx_at(void);                      /* frames */
unsigned rzx_frames(void);
const char *rzx_creator(void);

/* what a file's beginning tells, for the browser */
bool rzx_describe(const uint8_t *data, size_t n, char creator[24], char snapshot[8]);

#endif
