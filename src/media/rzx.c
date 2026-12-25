/*
 * frank-spectrum: RZX (see rzx.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Format: libspectrum's documentation, versions 0.12 and 0.13. A recorded frame is a number of
 * opcode fetches, not of T-states, and where INT falls was up to who recorded it. Those rules, each
 * from recordings that end only with it, are pico-speccy's (Rzx.cpp).
 */
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "inflate.h"
#include "rzx.h"
#include "snapshot.h"
#include "tapefile.h"
#include "zx.h"

enum { SHORT_FRAMES = 16 };         /* that left INs over: then it is lost */

static struct {
    uint8_t *data, *ins, *snap;
    size_t size, pos;               /* the next block */
    inflate_stream_t *z;
    const uint8_t *raw;             /* a block that is not packed */
    size_t raw_left;
    bool packed, on;
    unsigned frames, played, left, fetches, in_n, shorts;
    int rule, int_t;
    char creator[24];
} r;

void rzx_close(void)
{
    free(r.data);
    free(r.ins);
    free(r.snap);
    free(r.z);
    memset(&r, 0, sizeof r);
    zx.replay = false;
}

bool rzx_active(void) { return r.on; }
unsigned rzx_at(void) { return r.played; }
unsigned rzx_frames(void) { return r.frames; }
const char *rzx_creator(void) { return r.creator; }

/* the block at *pos, which goes on to the next; its id, 0 at the end */
static int block(const uint8_t *d, size_t size, size_t *pos, const uint8_t **body, size_t *n)
{
    const size_t at = *pos;
    size_t length;
    if (size < 5 || at > size - 5) return 0;
    length = le32(d + at + 1);
    if (length < 5 || length > size - at) return 0;
    *body = d + at + 5;
    *n = length - 5;
    *pos = at + length;
    return d[at];
}

static bool is_rzx(const uint8_t *d, size_t n) { return n >= 10 && !memcmp(d, "RZX!", 4); }

static void name_of(char to[24], const uint8_t *body)
{
    memcpy(to, body, 20);
    to[20] = 0;
    for (int i = 19; i >= 0 && (!to[i] || to[i] == ' '); i--) to[i] = 0;
}

bool rzx_open(uint8_t *data, size_t size)
{
    size_t pos = 10, n;
    const uint8_t *b;
    int id;
    rzx_close();
    r.data = data;
    r.size = size;
    r.pos = 10;
    if (!data || !is_rzx(data, size)) { rzx_close(); return false; }
    while ((id = block(data, size, &pos, &b, &n))) {
        if (id == 0x10 && n >= 24) name_of(r.creator, b);
        if (id == 0x80 && n >= 13) r.frames += le32(b);
    }
    r.ins = disk_malloc(65536);
    r.z = disk_malloc(sizeof *r.z);
    if (!r.ins || !r.z || !r.frames) { rzx_close(); return false; }
    r.rule = !strcmp(r.creator, "frank-spectrum") ? INT_OURS : !strncmp(r.creator, "SPIN", 4) ? INT_NOW : !strncmp(r.creator, "Fuse", 4) ? INT_GATE : INT_PULSE;
    return true;
}

int rzx_snapshot(char name[64], const uint8_t **data, size_t *size)
{
    size_t pos = r.pos, n;
    const uint8_t *b;
    int id;
    *data = NULL;
    *size = 0;
    name[0] = 0;
    while ((id = block(r.data, r.size, &pos, &b, &n))) {
        if (id == 0x80) return RZX_NONE;
        if (id != 0x30) continue;
        if (n < 12) return RZX_BROKEN;
        r.pos = pos;
        if (le32(b) & 1) {                      /* a checksum, and the name as it was there */
            const uint8_t *from = b + 16;
            size_t k = 0;
            for (size_t i = 16; i < n && b[i]; i++) if (b[i] == '/' || b[i] == '\\') from = b + i + 1;
            while (from + k < b + n && from[k] && k < 63) { name[k] = (char)from[k]; k++; }
            name[k] = 0;
            return k ? RZX_BESIDE : RZX_BROKEN;
        }
        memcpy(name, "a.", 2);
        memcpy(name + 2, b + 4, 4);
        name[6] = 0;
        *size = le32(b + 8);
        if (!(le32(b) & 2)) {
            *data = b + 12;
            if (*size > n - 12) *size = n - 12;
            return RZX_INSIDE;
        }
        if (*size > 4u << 20) return RZX_BROKEN;
        free(r.snap);
        r.snap = disk_malloc(*size + 1);
        if (!r.snap || inflate_zlib(r.snap, *size, b + 12, n - 12) != (long)*size) return RZX_BROKEN;
        *data = r.snap;
        return RZX_INSIDE;
    }
    return RZX_BROKEN;
}

static bool take(uint8_t *to, size_t n)
{
    if (r.packed) return inflate_read(r.z, to, n);
    if (n > r.raw_left) return false;
    memcpy(to, r.raw, n);
    r.raw += n;
    r.raw_left -= n;
    return true;
}

/* the next frame's numbers; a snapshot on the way goes into the machine */
static int next(bool *fresh)
{
    uint8_t h[4];
    unsigned n;
    while (!r.left) {
        size_t size;
        const uint8_t *b;
        const size_t at = r.pos;
        const int id = block(r.data, r.size, &r.pos, &b, &size);
        if (!id) return RZX_END;
        if (id == 0x30) {
            char name[64];
            const uint8_t *data;
            int model;
            r.pos = at;
            if (rzx_snapshot(name, &data, &size) != RZX_INSIDE) return RZX_LOST;
            model = snapshot_model(name, data, size);
            if (model < 0 || strcmp(zx_models[model].id, zx.model->id)) return RZX_LOST;
            zx_reset();
            if (!snapshot_load(name, data, size)) return RZX_LOST;
            *fresh = true;
        } else if (id == 0x80 && size > 13) {
            const unsigned t = le32(b + 5);
            r.left = le32(b);
            r.packed = le32(b + 9) & 2;
            if (le32(b + 9) & 1) return RZX_LOST;       /* encrypted; nobody has */
            if (r.packed) { if (!inflate_begin(r.z, b + 13, size - 13)) return RZX_LOST; }
            else { r.raw = b + 13; r.raw_left = size - 13; }
            if (*fresh && t < zx.frame_t) zx.t = (int)t;
        }
    }
    r.left--;
    if (!take(h, 4)) return RZX_LOST;
    r.fetches = le16(h);
    n = le16(h + 2);
    if (n != 0xFFFF) {                          /* else: the same as the last */
        r.in_n = n;
        if (n && !take(r.ins, n)) return RZX_LOST;
    }
    return RZX_PLAYS;
}

static bool first;
bool rzx_start(void)
{
    bool fresh = true;
    if (!r.data || next(&fresh) != RZX_PLAYS) return false;
    /* Spectaculator's INT is 32 T-states less what its last instruction overran, which is not in the file:
     * 16 is right for all that are known */
    r.int_t = !strncmp(r.creator, "Spectaculator", 13) ? 16 : zx.model->int_t;
    first = r.on = true;
    return true;
}

int rzx_frame(void)
{
    bool fresh = false;
    int state;
    zx.replay = true;
    zx.replay_over = false;
    zx.replay_in = r.ins;
    zx.replay_n = r.in_n;
    zx_frame_replay(r.fetches, first ? INT_NONE : r.rule, r.int_t);
    zx.replay = false;
    r.played++;
    if (zx.replay_over || (zx.replay_n && ++r.shorts >= SHORT_FRAMES)) state = RZX_LOST;
    else state = next(&fresh);
    first = fresh;
    if (state != RZX_PLAYS) r.on = false;
    return state;
}
