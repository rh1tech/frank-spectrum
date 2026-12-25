/*
 * frank-spectrum: deflate, taken apart again (see inflate.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The state stops and goes on after any byte. Canonical Huffman codes read a bit at a time by how many there are of each length:
 * small rather than fast, for files of a few hundred KB.
 */
#include <stdbool.h>
#include <string.h>
#include "inflate.h"

#define s (*z)          /* the state that is worked on */
static struct inflate_state *z;

static unsigned bits(int n)
{
    unsigned v;
    while (s.have < n) {
        if (s.at >= s.size) { s.bad = true; return 0; }
        s.bits |= (uint32_t)s.in[s.at++] << s.have;
        s.have += 8;
    }
    v = s.bits & ((1u << n) - 1);
    s.bits >>= n;
    s.have -= n;
    return v;
}

static void put(uint8_t v)
{
    if (s.n >= s.room) { s.bad = true; return; }
    if (s.out) s.out[s.n & s.mask] = v;
    s.n++;
}

/* false: more codes than there can be of these lengths */
static bool make(inflate_code_t *c, const uint8_t *length, int n)
{
    uint16_t at[16];
    int left = 1;
    memset(c->count, 0, sizeof c->count);
    for (int i = 0; i < n; i++) c->count[length[i]]++;
    c->count[0] = 0;
    for (int l = 1; l < 16; l++) if ((left = left * 2 - c->count[l]) < 0) return false;
    at[1] = 0;
    for (int l = 1; l < 15; l++) at[l + 1] = (uint16_t)(at[l] + c->count[l]);
    for (int i = 0; i < n; i++) if (length[i]) c->symbol[at[length[i]]++] = (uint16_t)i;
    return true;
}

static int symbol(const inflate_code_t *c)
{
    int code = 0, first = 0, at = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)bits(1);
        if (s.bad) return 0;
        if (code - c->count[l] < first) return c->symbol[at + code - first];
        at += c->count[l];
        first = (first + c->count[l]) << 1;
        code <<= 1;
    }
    s.bad = true;
    return 0;
}

/* the next literal, or the next match to copy, or the block's end */
static void token(void)
{
    static const uint16_t base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    int v = symbol(&s.lengths), k;
    if (s.bad) return;
    if (v == 256) { s.within = HEADER; return; }
    if (v < 256) { put((uint8_t)v); return; }
    if ((v -= 257) >= 29) { s.bad = true; return; }
    s.run = base[v] + bits(extra[v]);
    k = symbol(&s.distances);
    if (s.bad || k >= 30) { s.bad = true; return; }
    s.back = dbase[k] + bits(k < 2 ? 0 : k / 2 - 1);
    if (s.back > s.n) s.bad = true;
}

static bool header(void)
{
    uint8_t length[320];
    unsigned kind;
    if (s.last) { s.within = DONE; return true; }
    s.last = bits(1);
    kind = bits(2);
    if (s.bad) return false;
    if (kind == 0) {
        unsigned n;
        s.bits = 0;
        s.have = 0;
        if (s.size - s.at < 4) return false;
        n = s.in[s.at] | (unsigned)s.in[s.at + 1] << 8;
        if ((n ^ 0xFFFF) != (s.in[s.at + 2] | (unsigned)s.in[s.at + 3] << 8)) return false;
        s.at += 4;
        if (s.size - s.at < n) return false;
        s.run = n;
        s.within = n ? STORED : HEADER;
    } else if (kind == 1) {
        memset(length, 8, 144);
        memset(length + 144, 9, 112);
        memset(length + 256, 7, 24);
        memset(length + 280, 8, 8);
        make(&s.lengths, length, 288);
        memset(length, 5, 30);
        make(&s.distances, length, 30);
        s.within = CODES;
    } else if (kind == 2) {
        static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
        const int nl = (int)bits(5) + 257, nd = (int)bits(5) + 1, nc = (int)bits(4) + 4;
        int i = 0;
        if (s.bad || nl > 286 || nd > 30) return false;
        memset(length, 0, 19);
        for (; i < nc; i++) length[order[i]] = (uint8_t)bits(3);
        if (!make(&s.lengths, length, 19)) return false;
        for (i = 0; i < nl + nd && !s.bad;) {
            const int v = symbol(&s.lengths);
            int n = 1;
            uint8_t fill = (uint8_t)v;
            if (v == 16) { if (!i) return false; fill = length[i - 1]; n = 3 + (int)bits(2); }
            else if (v > 16) { fill = 0; n = v == 17 ? 3 + (int)bits(3) : 11 + (int)bits(7); }
            if (i + n > nl + nd) return false;
            while (n--) length[i++] = fill;
        }
        if (s.bad || !length[256] || !make(&s.lengths, length, nl) || !make(&s.distances, length + nl, nd)) return false;
        s.within = CODES;
    } else return false;
    return true;
}

/* until n bytes are out, or there are no more */
static void go(size_t n)
{
    while (s.n < n && !s.bad && s.within != DONE) {
        if (s.within == HEADER) { if (!header()) s.bad = true; }
        else if (s.within == STORED) { put(s.in[s.at++]); if (!--s.run) s.within = HEADER; }
        else if (s.run) { put(s.out ? s.out[(s.n - s.back) & s.mask] : 0); s.run--; }
        else token();
    }
}

long inflate_raw(uint8_t *out, size_t room, const uint8_t *in, size_t size)
{
    static struct inflate_state one;
    z = &one;
    memset(z, 0, sizeof *z);
    s.in = in; s.size = size; s.out = out; s.room = room; s.mask = ~(size_t)0;
    go(~(size_t)0);
    return s.bad ? -1 : (long)s.n;
}

static bool zlib(const uint8_t *in, size_t size) { return size >= 6 && (in[0] & 15) == 8 && !((in[0] << 8 | in[1]) % 31) && !(in[1] & 0x20); }

long inflate_zlib(uint8_t *out, size_t room, const uint8_t *in, size_t size)
{
    return zlib(in, size) ? inflate_raw(out, room, in + 2, size - 2) : -1;
}

bool inflate_begin(inflate_stream_t *st, const uint8_t *in, size_t size)
{
    z = &st->state;
    memset(z, 0, sizeof *z);
    if (!zlib(in, size)) { s.bad = true; return false; }
    s.in = in + 2; s.size = size - 2; s.out = st->window; s.room = ~(size_t)0; s.mask = sizeof st->window - 1;
    return true;
}

bool inflate_read(inflate_stream_t *st, uint8_t *out, size_t n)
{
    z = &st->state;
    while (n) {
        const size_t from = s.n, part = n < 4096 ? n : 4096;
        go(from + part);
        if (s.n != from + part) return false;
        for (size_t i = 0; i < part; i++) out[i] = st->window[(from + i) & s.mask];
        out += part;
        n -= part;
    }
    return true;
}
#undef s

size_t deflate_stored(uint8_t *out, const uint8_t *in, size_t size)
{
    size_t n = 0;
    do {
        const size_t part = size > 65535 ? 65535 : size;
        size -= part;
        if (out) {
            out[n] = !size;
            out[n + 1] = (uint8_t)part; out[n + 2] = (uint8_t)(part >> 8);
            out[n + 3] = (uint8_t)~part; out[n + 4] = (uint8_t)(~part >> 8);
            memcpy(out + n + 5, in, part);
            in += part;
        }
        n += 5 + part;
    } while (size);
    return n;
}

uint32_t crc32_of(uint32_t c, const uint8_t *data, size_t size)
{
    c = ~c;
    while (size--) {
        c ^= *data++;
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}
