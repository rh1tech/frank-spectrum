/*
 * frank-spectrum: a real recorder (see cassette.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "cassette.h"
#include "zx.h"

enum { EDGES = 1024, LATE = 30000 };        /* us: more than a frame, and what one may be late */
static uint32_t edge[EDGES];                /* its time; bit 0: the level from then on */
static volatile uint32_t head;
static uint32_t tail;
static uint32_t start;                      /* the wall's time that this frame's T-state 0 has; and its fraction */
static uint64_t rest;
static bool runs;
static uint8_t level;
unsigned cassette_edges(void) { return head; }

ZX_FAST void cassette_edge(uint32_t us, bool now)
{
    if (head - tail >= EDGES) return;
    edge[head % EDGES] = (us & ~1u) | now;
    __atomic_store_n(&head, head + 1, __ATOMIC_RELEASE);
}

/* the changes until then have been */
static void until(uint32_t us)
{
    while (tail != __atomic_load_n(&head, __ATOMIC_ACQUIRE) && (int32_t)(us - (edge[tail % EDGES] & ~1u)) >= 0) level = edge[tail++ % EDGES] & 1;
}

void cassette_frame(uint32_t us)
{
    if (runs) {
        const uint64_t frame = (uint64_t)zx.frame_t * 1000000u + rest;
        start += (uint32_t)(frame / zx.model->cpu_hz);
        rest = frame % zx.model->cpu_hz;
    }
    /* the display's clock is not the machine's: a frame's worth either way is let go, and then it jumps */
    if (!runs || us - LATE - start + 15000u > 30000u) { start = us - LATE; rest = 0; }
    runs = true;
    until(start);                           /* nobody may have listened */
}

int cassette_ear(int t)
{
    const uint32_t us = start + (uint32_t)((uint64_t)(t < 0 ? 0 : t) * 1000000u / zx.model->cpu_hz);
    const uint8_t was = level;
    until(us);
    if (level != was) sound_ear(t, level);
    return level;
}
