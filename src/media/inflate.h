/*
 * frank-spectrum: deflate, taken apart again: RFC 1951, and RFC 1950's zlib around it
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_INFLATE_H
#define FRANK_INFLATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* how many bytes came out, never more than room; -1: it is broken, or there is more than that.
 * out NULL: they are only counted (room is the limit still). */
long inflate_raw(uint8_t *out, size_t room, const uint8_t *in, size_t size);
long inflate_zlib(uint8_t *out, size_t room, const uint8_t *in, size_t size);
/* the same a piece at a time, from data that stays where it is; 34 KB of state */
typedef struct { uint16_t count[16], symbol[288]; } inflate_code_t;
struct inflate_state {
    const uint8_t *in;
    size_t size, at;
    uint8_t *out;
    size_t room, n, mask;
    uint32_t bits;
    int have;
    bool bad, last;
    enum { HEADER, STORED, CODES, DONE } within;
    unsigned run, back;             /* a match, or what is left of a stored block */
    inflate_code_t lengths, distances;
};
typedef struct { struct inflate_state state; uint8_t window[32768]; } inflate_stream_t;
bool inflate_begin(inflate_stream_t *st, const uint8_t *zlib, size_t size);
bool inflate_read(inflate_stream_t *st, uint8_t *out, size_t n);   /* false: there are not that many */
/* the same data in stored blocks, for who has to write some; out NULL: how many bytes that takes */
size_t deflate_stored(uint8_t *out, const uint8_t *in, size_t size);
uint32_t crc32_of(uint32_t crc, const uint8_t *data, size_t size);   /* begin with 0 */

#endif
