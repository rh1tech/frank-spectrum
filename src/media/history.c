/*
 * frank-spectrum: the last minute (see history.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdlib.h>
#include <string.h>
#include "debug.h"
#include "disk.h"
#include "history.h"
#include "rzxrec.h"
#include "szx.h"
#include "zx.h"

enum { RING = 512 * 1024, FRAMES = 4096, ROOM = 8 * (16384 + 11) + 4096 };
typedef struct { uint32_t at; uint32_t n; } frame_t;       /* where its INs are: never two parts */
typedef struct { uint8_t *data; size_t size; uint32_t frame; int model; bool broken; rec_place_t rec; } mark_t;

static uint8_t *ring;
static frame_t *frames;                     /* by number % FRAMES */
static uint32_t now, head;                  /* the frame that comes or is half done; where its INs go */
static bool keep;
static mark_t marks[HISTORY_MARKS], here;   /* here: the start of the debugger's frame */
static int first, count;                    /* of marks[]: the oldest, and how many */
static int since, kind;                    /* frames since the last one; the model */

static mark_t *mark(int i) { return &marks[(first + i) % HISTORY_MARKS]; }
int history_marks(void) { return count; }

static bool memory(void)
{
    if (!ring) ring = disk_malloc(RING);
    if (!frames) frames = disk_malloc(FRAMES * sizeof *frames);
    return ring && frames;
}

bool history_keep(bool on) { keep = on && memory(); if (!keep) history_forget(); return keep || !on; }
bool history_can(void) { return zx.model->ram_banks <= 8 && zx.shadow == SHADOW_NONE; }
void history_forget(void) { count = first = since = 0; here.size = 0; }

void history_hole(void)
{
    for (int i = 0; i < count; i++) mark(i)->broken = true;
    here.size = 0;
    if (rec_active()) rec_stop();
}

/* its INs are still there */
static bool known(uint32_t f) { return f < now && now - f < FRAMES - 1 && head - frames[f % FRAMES].at <= RING - HISTORY_FRAME; }

void history_begin(void)
{
    zx.log = false;
    zx.log_n = zx.fetches = 0;
    if (!(rec_active() ? memory() : keep && history_can()) || zx.replay) return;
    if (head % RING > RING - HISTORY_FRAME) head += RING - head % RING;
    frames[now % FRAMES].at = head;
    zx.log = true;
    zx.log_in = ring + head % RING;
    zx.log_room = HISTORY_FRAME;
}

void history_end(void)
{
    if (!zx.log) { history_hole(); return; }
    zx.log = false;
    frames[now % FRAMES].n = zx.log_n;
    if (rec_active()) rec_frame(zx.log_in, zx.log_n, zx.fetches);
    head += zx.log_n;
    now++;
}

bool history_debug_frame(void)
{
    if (!debug_part()) history_begin();
    if (!debug_frame()) return false;
    history_end();
    return true;
}

static mark_t *to;
static bool put(const void *p, size_t n)
{
    if (to->size + n > ROOM) return false;
    memcpy(to->data + to->size, p, n);
    to->size += n;
    return true;
}

static bool save(mark_t *m, int model)
{
    if (!m->data && !(m->data = disk_malloc(ROOM))) return false;
    to = m;
    m->size = 0;
    m->frame = now;
    m->model = model;
    m->broken = !history_can();
    m->rec = rec_place();
    return szx_save(model, put);
}

void history_tick(int model)
{
    kind = model;
    if (!keep || zx.model->ram_banks > 8 || zx.shadow == SHADOW_DIVMMC || ++since < HISTORY_EVERY || shadow_in_now()) return;
    since = 0;
    if (count == HISTORY_MARKS) { first = (first + 1) % HISTORY_MARKS; count--; }
    if (save(mark(count), model)) count++;
}

static bool load(const mark_t *m)
{
    const uint8_t issue2 = zx.issue2;
    zx_reset();
    if (!szx_load(m->data, m->size)) return false;
    zx.issue2 = issue2;
    return true;
}

bool history_undo(void)
{
    mark_t *m;
    if (!count) return false;
    m = mark(--count);
    zx.log = false;
    here.size = 0;
    now = m->frame;
    since = 0;
    rec_back(m->rec);
    debug_drop();
    return load(m);
}

/* a frame that has been, again */
static void feed(uint32_t f)
{
    zx.replay = true;
    zx.replay_over = false;
    zx.fetches = 0;
    zx.replay_in = ring + frames[f % FRAMES].at % RING;
    zx.replay_n = frames[f % FRAMES].n;
}
static bool again(uint32_t f)
{
    feed(f);
    zx_frame();
    zx.replay = false;
    return !zx.replay_over && !zx.replay_n;
}

/* the machine at the start of that frame */
static bool start_of(uint32_t f)
{
    const mark_t *m = here.size && here.frame <= f ? &here : NULL;
    for (int i = count - 1; i >= 0; i--) if (mark(i)->frame <= f) { if (mark(i)->broken) break; if (!m || mark(i)->frame > m->frame) m = mark(i); break; }
    if (!m || (m->frame < f && !known(m->frame)) || !load(m)) return false;
    for (uint32_t i = m->frame; i < f; i++) if (!again(i)) return false;
    return true;
}

static bool quiet(bool on) { zx.quiet = on; sound_mute(on); return true; }

/* the INs of the frame that is half done count as well */
static void close_frame(void) { if (debug_part()) frames[now % FRAMES].n = zx.log_n; }

/* ones instructions into that frame, and from there on it is the present */
static bool go(uint32_t f, unsigned ones)
{
    bool ok = start_of(f);
    if (ok) {
        const uint32_t was = now;
        now = f;
        if (here.frame != f || !here.size) save(&here, kind);
        now = was;
        for (int i = 0; i < count; i++) if (mark(i)->frame > f) { count = i; break; }
        if (ones) {
            feed(f);
            zx_part_begin();
            while (zx.ones < ones && !zx_part_done()) zx_part_one();
            zx.replay = false;
            ok = !zx.replay_over;
        }
    }
    debug_at(ok && ones);
    if (ok) {
        const frame_t *const x = &frames[f % FRAMES];
        /* a frame that was not begun has no place for its INs yet */
        if (f < now || ones) head = x->at;
        now = f;
        zx.log = false;
        if (ones) {
            zx.log = true;
            zx.log_in = ring + x->at % RING;
            zx.log_room = HISTORY_FRAME;
            zx.log_n = x->n - zx.replay_n;
        }
    }
    return ok;
}

/* how many instructions that frame has; with until, what the last one is that was spied, or -1 */
static int walk(uint32_t f, unsigned limit, bool find)
{
    int last = -1, n;
    if (!start_of(f)) return -1;
    feed(f);
    zx_part_begin();
    while (zx.ones < limit && !zx_part_done()) {
        zx.spied = false;
        zx_part_one();
        if (zx.spied) last = (int)zx.ones - 1;
    }
    n = (int)zx.ones;
    zx.replay = false;
    return find ? last : n;
}

static bool can(void)
{
    if (!history_can() || (!count && !here.size)) return false;
    close_frame();
    return true;
}

/* whatever failed: back to where it was */
static bool there(bool ok, uint32_t f, unsigned ones, uint32_t was, unsigned was_ones)
{
    zx.spies = 0;
    zx_map();
    if (ok) ok = go(f, ones);
    if (!ok) go(was, was_ones);
    else if (f != was || ones != was_ones) rec_stop();      /* it cannot be cut inside of a frame */
    ula_run(zx.t);
    quiet(false);
    return ok;
}

bool history_step(void)
{
    const uint32_t f = now;
    const unsigned at = debug_part() ? zx.ones : 0;
    int n;
    if (!can()) return false;
    quiet(true);
    if (at) return there(true, f, at - 1, f, at);
    n = f ? walk(f - 1, ~0u, false) : -1;
    return there(n > 0, f - 1, (unsigned)n - 1, f, at);
}

bool history_frame(void)
{
    const uint32_t f = now;
    const unsigned at = debug_part() ? zx.ones : 0;
    if (!can()) return false;
    quiet(true);
    return there(at || f, at ? f : f - 1, 0, f, at);
}

bool history_find(const uint16_t *at, int n, bool fetch, bool (*tick)(void))
{
    const uint32_t f = now;
    const unsigned ones = debug_part() ? zx.ones : 0;
    uint32_t end = f, hit = 0;
    int found = -1;
    if (n < 1 || n > 8 || !can()) return false;
    quiet(true);
    memcpy(zx.spy, at, (unsigned)n * sizeof *at);
    zx.spy_fetch = fetch;
    zx.spies = (uint8_t)n;
    if (ones && (found = walk(f, ones, true)) >= 0) hit = f;
    /* from one state to the next, the last ones first; in each only the last frame that has one is looked at closely */
    for (int i = count - 1, k = 0; found < 0 && i >= 0; i--) {
        const uint32_t from = mark(i)->frame;
        bool any = false;
        if (from >= end) continue;
        if (mark(i)->broken || !known(from) || !load(mark(i))) break;
        for (uint32_t x = from; x < end; x++) {
            zx.spied = false;
            if (!again(x)) goto out;
            if (zx.spied) { hit = x; any = true; }
            if (tick && ++k % 10 == 0 && !tick()) goto out;
        }
        if (any) found = walk(hit, ~0u, true);
        end = from;
    }
out:
    return there(found >= 0, hit, (unsigned)found, f, ones);
}

bool history_trace(uint8_t *trace)
{
    const uint32_t f = now;
    const unsigned at = debug_part() ? zx.ones : 0;
    bool ok;
    if (!can() || (!at && !f)) return false;
    quiet(true);
    memset(trace, 0, zx.frame_t);
    ok = start_of(at ? f : f - 1);
    zx.trace = trace;
    if (ok && !at) again(f - 1);
    if (ok && at) {
        feed(f);
        zx_part_begin();
        while (zx.ones < at) zx_part_one();
        zx.replay = false;
    }
    zx.trace = NULL;
    there(true, f, at, f, at);
    return ok;
}
