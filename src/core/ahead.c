/*
 * frank-spectrum: a frame that has not been yet (see ahead.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Its memory is 128 KB: too much to copy twice in a frame. So no page of 256 bytes can be written to at first; the
 * first write to one keeps what is there, and then it is like any other.
 */
#include <string.h>
#include "ahead.h"
#include "zx.h"

static uint8_t *keep;
static uint32_t have[16];           /* a bit for each page */
static uint16_t page[512];          /* in the order they were kept in */
static int pages;

bool ahead_can(void) { return zx.model->ram_banks <= 8 && zx.shadow == SHADOW_NONE && !zx.ear && !zx.replay && !zx.low_ram; }
int ahead_pages(void) { return pages; }

ZX_FAST bool ahead_kept(const uint8_t *at)
{
    const size_t n = (size_t)(at - zx_ram[0]) >> 8;
    return n >= 512 || have[n >> 5] >> (n & 31) & 1;
}

ZX_FAST void ahead_keep(const uint8_t *at)
{
    const size_t n = (size_t)(at - zx_ram[0]) >> 8;
    if (n >= 512 || have[n >> 5] >> (n & 31) & 1) return;
    have[n >> 5] |= 1u << (n & 31);
    page[pages] = (uint16_t)n;
    memcpy(keep + pages++ * 256, zx_ram[0] + n * 256, 256);
}

void ahead_frame(uint8_t *room)
{
    zx_t *const was = (zx_t *)(void *)(room + 8 * 16384);
    _Static_assert(sizeof *was <= AHEAD_ROOM - 8 * 16384, "there is no room for it");
    keep = room;
    memset(have, 0, sizeof have);
    pages = 0;
    *was = zx;
    sound_aside(true);
    zx.quiet = zx.ahead = true;
    zx_map();
    zx_frame();
    for (int i = 0; i < pages; i++) memcpy(zx_ram[0] + page[i] * 256, keep + i * 256, 256);
    zx = *was;
    zx_map();
    sound_aside(false);
}
