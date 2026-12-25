/*
 * frank-spectrum: what is in a tape's file: its blocks and their names
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>
#include "tapefile.h"

/* ---- the file's blocks ------------------------------------------------------------------ */

int tapefile_format(const uint8_t *d, size_t size)
{
    if (size >= 10 && !memcmp(d, "ZXTape!\x1A", 8)) return F_TZX;
    if (size >= 8 && !memcmp(d, "PZXT", 4)) return F_PZX;
    if (size >= 0x20 && !memcmp(d, "Compressed Square Wave\x1A", 23)) return F_CSW;
    return size >= 4 && 2 + le16(d) <= size && le16(d) ? F_TAP : F_NONE;
}

size_t tapefile_first(int format) { return format == F_TZX ? 10 : 0; }

/* the length of the one at `at`, all of it; 0: none is there, or not all of it. A TAP's last may be cut short. */
size_t tapefile_next(int format, const uint8_t *d, size_t size, size_t at)
{
    const size_t left = at < size ? size - at : 0;
    const uint8_t *const p = d + at, *const b = p + 1;
    uint64_t n;

    if (format == F_CSW) return at ? 0 : size;
    if (format == F_TAP) {
        if (left < 3 || !le16(p)) return 0;
        n = 2 + le16(p);
        return n < left ? (size_t)n : left;
    }
    if (format == F_PZX) {
        if (left < 8) return 0;
        n = 8 + (uint64_t)le32(p + 4);
        return n <= left ? (size_t)n : 0;
    }
    if (left < 1) return 0;
#define NEED(k) if (left < 1 + (k)) return 0
    switch (p[0]) {
    case 0x10: NEED(4); n = 5 + le16(b + 2); break;
    case 0x11: NEED(18); n = 19 + le24(b + 15); break;
    case 0x12: n = 5; break;
    case 0x13: NEED(1); n = 2 + 2 * b[0]; break;
    case 0x14: NEED(10); n = 11 + le24(b + 7); break;
    case 0x15: NEED(8); n = 9 + le24(b + 5); break;
    case 0x20: case 0x23: case 0x24: n = 3; break;
    case 0x21: case 0x30: NEED(1); n = 2 + b[0]; break;
    case 0x22: case 0x25: case 0x27: n = 1; break;
    case 0x26: NEED(2); n = 3 + 2 * le16(b); break;
    case 0x28: case 0x32: NEED(2); n = 3 + le16(b); break;
    case 0x31: NEED(2); n = 3 + b[1]; break;
    case 0x33: NEED(1); n = 2 + 3 * b[0]; break;
    case 0x34: n = 9; break;
    case 0x35: NEED(20); n = 21 + (uint64_t)le32(b + 16); break;
    case 0x40: NEED(4); n = 5 + le24(b + 1); break;
    case 0x5A: n = 10; break;
    default: NEED(4); n = 5 + (uint64_t)le32(b); break;     /* #18, #19, #2A, #2B, and what is not known yet */
    }
#undef NEED
    return n <= left ? (size_t)n : 0;
}

/* ---- the list ---------------------------------------------------------------------------------- */

static void letters(char *out, const uint8_t *from, size_t n)
{
    size_t i;
    if (n > 30) n = 30;
    for (i = 0; i < n; i++) out[i] = from[i] >= 32 && from[i] < 127 ? (char)from[i] : ' ';
    while (i && out[i - 1] == ' ') i--;
    out[i] = 0;
}

static void saved_text(tape_block_t *o, const char *kind)
{
    static const char *const kinds[4] = { "Program", "Numbers", "Letters", "Bytes" };
    char name[32];
    if (o->length == 19 && !o->bytes[0] && o->bytes[1] < 4) {
        letters(name, o->bytes + 2, 10);
        snprintf(o->text, sizeof o->text, "%s: %s", kinds[o->bytes[1]], name);
    } else snprintf(o->text, sizeof o->text, "%s, %lu bytes", kind, (unsigned long)(o->length > 2 ? o->length - 2 : o->length));
}

bool tapefile_describe(int format, const uint8_t *b, size_t n, tape_block_t *o)
{
    char text[32];
    memset(o, 0, sizeof *o);
    if (format == F_TAP) {
        o->bytes = b + 2;
        o->length = n - 2;
        saved_text(o, "Data");
        return true;
    }
    if (format == F_CSW) { snprintf(o->text, sizeof o->text, "Recording"); return true; }
    if (format == F_PZX) {
        const uint8_t *const d = b + 8;
        if (!memcmp(b, "PULS", 4)) { if (n > 24) snprintf(o->text, sizeof o->text, "Recording"); return n > 24; }
        if (!memcmp(b, "BRWS", 4)) { letters(text, d, n - 8); snprintf(o->text, sizeof o->text, "- %s", text); return true; }
        if (!memcmp(b, "DATA", 4) && n >= 16 && 16 + 2u * (d[6] + d[7]) + (size_t)(((uint64_t)(le32(d) & 0x7FFFFFFF) + 7) / 8) <= n) {
            o->bytes = d + 8 + 2 * (d[6] + d[7]);
            o->length = (size_t)(((uint64_t)(le32(d) & 0x7FFFFFFF) + 7) / 8);
            saved_text(o, d[6] == 2 && d[7] == 2 && tapefile_near(le16(d + 8), ZERO) && tapefile_near(le16(d + 12), ONE) ? "Data" : "Fast data");
            return true;
        }
        if (!memcmp(b, "STOP", 4)) { snprintf(o->text, sizeof o->text, "Stop the tape"); return true; }
        return false;
    }
    switch (b[0]) {
    case 0x10: o->bytes = b + 5; o->length = n - 5; saved_text(o, "Data"); return true;
    case 0x11: o->bytes = b + 19; o->length = n - 19; saved_text(o, "Fast data"); return true;
    case 0x14: o->bytes = b + 11; o->length = n - 11; saved_text(o, "Pure data"); return true;
    case 0x15: case 0x18: snprintf(o->text, sizeof o->text, "Recording"); return true;
    case 0x19: snprintf(o->text, sizeof o->text, "Special data"); return true;
    case 0x20: if (le16(b + 1)) return false; /* fall through */
    case 0x2A: snprintf(o->text, sizeof o->text, b[0] == 0x20 ? "Stop the tape" : "Stop the tape on a 48K"); return true;
    case 0x21: case 0x30: letters(text, b + 2, b[1]); snprintf(o->text, sizeof o->text, "- %s", text); return true;
    default: return false;
    }
}

/* the file's n-th for a list, or, with `offset`, the last one that is not behind it */
int tapefile_walk(const uint8_t *data, size_t size, int n, size_t offset, tape_block_t *out, size_t *at_out)
{
    const int format = tapefile_format(data, size);
    size_t at = tapefile_first(format), k;
    tape_block_t b;
    int i = 0;
    if (!format) return 0;
    for (; (k = tapefile_next(format, data, size, at)); at += k) {
        if (at > offset) break;
        if (!tapefile_describe(format, data + at, k, &b)) continue;
        if (i++ != n) continue;
        if (out) *out = b;
        if (at_out) *at_out = at;
        break;
    }
    return i;
}

int tape_blocks(const uint8_t *data, size_t size) { return tapefile_walk(data, size, -1, size, NULL, NULL); }
bool tape_block(const uint8_t *data, size_t size, int n, tape_block_t *out) { return n >= 0 && tapefile_walk(data, size, n, size, out, NULL) == n + 1; }
