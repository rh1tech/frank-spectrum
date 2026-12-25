/*
 * frank-spectrum: what is in a tape's file: its blocks and their names
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_TAPEFILE_H
#define FRANK_TAPEFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { F_NONE, F_TAP, F_TZX, F_PZX, F_CSW };
enum { PILOT = 2168, SYNC1 = 667, SYNC2 = 735, ZERO = 855, ONE = 1710 };     /* the ROM's pulses, in T-states */

static inline unsigned le16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static inline uint32_t le24(const uint8_t *p) { return le16(p) | (uint32_t)p[2] << 16; }
static inline uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }
static inline bool tapefile_near(unsigned a, unsigned b) { return a > b - b / 10 && a < b + b / 10; }

int tapefile_format(const uint8_t *data, size_t size);      /* by what is in it */
size_t tapefile_first(int format);
/* the length of the block at `at`, all of it; 0: none is there, or not all of it. A TAP's last may be cut short. */
size_t tapefile_next(int format, const uint8_t *data, size_t size, size_t at);

/* the blocks as a list has them. Text: "Program: manic", "Fast data, 6912 bytes" */
typedef struct { char text[48]; const uint8_t *bytes; size_t length; } tape_block_t;    /* bytes: flag, data, parity; or NULL */
bool tapefile_describe(int format, const uint8_t *block, size_t n, tape_block_t *out);     /* false: not one for a list */
int tape_blocks(const uint8_t *data, size_t size);
bool tape_block(const uint8_t *data, size_t size, int n, tape_block_t *out);    /* false: there is none */
/* the n-th block and where it is; how many were gone past. n < 0: all that begin no later than offset */
int tapefile_walk(const uint8_t *data, size_t size, int n, size_t offset, tape_block_t *out, size_t *at);

#endif
