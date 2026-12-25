/*
 * frank-spectrum: RZX, out (see rzxrec.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Format: libspectrum's documentation. One snapshot, SZX, and one block of frames, neither packed. A player begins
 * without an INT: so the snapshot is from after the frame's, when it is high again.
 */
#include <string.h>
#include "disk.h"
#include "history.h"
#include "rzxrec.h"
#include "szx.h"
#include "zx.h"

enum { BLOCK = 18, EVERY = 500 };           /* the frames' block's own bytes; so often it is made whole */
static struct {
    const rec_file_t *f;
    bool on, ok;
    uint32_t size, block, frames;
    unsigned skip_n, skip_fetches;          /* of the first frame: before the snapshot */
    uint8_t *last;                          /* the last frame's INs, */
    unsigned last_n;                        /* so many; ~0: they are not known */
} r;

static void set32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> i * 8); }
static bool put(const void *p, size_t n)
{
    r.ok = r.ok && r.f->write(p, n);
    r.size += (uint32_t)n;
    return r.ok;
}
static uint32_t counted;
static bool count(const void *p, size_t n) { (void)p; counted += (uint32_t)n; return true; }

bool rec_active(void) { return r.on; }
unsigned rec_frames(void) { return r.frames; }
rec_place_t rec_place(void) { return (rec_place_t){ r.on && r.frames ? r.size : 0, r.frames }; }

/* the block's length and count, as they are now */
static bool whole(void)
{
    uint8_t b[4];
    r.ok = r.ok && r.f->seek(r.block + 1);
    set32(b, r.size - r.block);
    r.ok = r.ok && r.f->write(b, 4);
    set32(b, r.frames);
    r.ok = r.ok && r.f->write(b, 4) && r.f->seek(r.size) && r.f->sync();
    return r.ok;
}

static bool begin(int model)
{
    uint8_t b[64] = "RZX!\0\15";
    r.size = r.frames = 0;
    r.ok = true;
    r.last_n = ~0u;
    b[10] = 0x10;
    set32(b + 11, 29);
    memcpy(b + 15, "frank-spectrum", 14);
    b[35] = 1;
    put(b, 39);
    counted = 0;
    szx_save(model, count);
    memset(b, 0, 17);
    b[0] = 0x30;
    set32(b + 1, 17 + counted);
    memcpy(b + 9, "szx", 3);
    set32(b + 13, counted);
    put(b, 17);
    r.ok = r.ok && szx_save(model, put);
    r.block = r.size;
    memset(b, 0, BLOCK);
    b[0] = 0x80;
    set32(b + 1, BLOCK);
    set32(b + 10, (uint32_t)zx.t);
    put(b, BLOCK);
    return whole();
}

bool rec_can(void) { return zx.shadow == SHADOW_NONE && !zx.model->turbo_waits && zx.model->paging != PAGING_1024 && !zx.low_ram && !zx.replay; }

bool rec_start(int model, const rec_file_t *file)
{
    bool ok;
    if (r.on || !rec_can() || (!r.last && !(r.last = disk_malloc(HISTORY_FRAME)))) return false;
    r.f = file;
    r.on = true;                            /* the log has to be there */
    history_begin();
    if (!zx.log) { r.on = false; return false; }
    zx_part_begin();
    while (zx.t < zx.model->int_t + zx.late || zx.cpu.state & Z80_SHIELD) zx_part_one();
    zx_part_one();                          /* that one saw INT go */
    while (zx.cpu.state & Z80_SHIELD) zx_part_one();
    r.skip_n = zx.log_n;
    r.skip_fetches = zx.fetches;
    ok = begin(model);
    while (!zx_part_done()) zx_part_one();
    zx_part_end();
    if (!ok) r.on = false;
    history_end();
    return ok;
}

bool rec_frame(const uint8_t *in, unsigned n, unsigned fetches)
{
    uint8_t b[4];
    bool same;
    if (!r.on) return false;
    in += r.skip_n; n -= r.skip_n; fetches -= r.skip_fetches;
    r.skip_n = r.skip_fetches = 0;
    same = n && n == r.last_n && !memcmp(in, r.last, n);
    b[0] = (uint8_t)fetches; b[1] = (uint8_t)(fetches >> 8);
    b[2] = same ? 0xFF : (uint8_t)n; b[3] = same ? 0xFF : (uint8_t)(n >> 8);
    put(b, 4);
    if (!same) {
        if (n) put(in, n);
        memcpy(r.last, in, n);
        r.last_n = n;
    }
    r.frames++;
    if (r.frames % EVERY == 0) whole();
    return r.ok;
}

void rec_back(rec_place_t to)
{
    if (!r.on) return;
    if (!to.size) { rec_stop(); return; }
    r.size = to.size;
    r.frames = to.frames;
    r.last_n = ~0u;
    r.ok = r.ok && r.f->seek(r.size) && r.f->cut();
    whole();
}

bool rec_stop(void)
{
    if (!r.on) return true;
    whole();
    r.on = false;
    return r.ok;
}
