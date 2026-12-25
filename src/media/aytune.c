/*
 * frank-spectrum: AY files
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A 128K whose lowest 16 KB are RAM with a few instructions at 0: call the tune's
 * start, then its player at every interrupt. All pointers in the file are big-endian
 * and count from where they are.
 */
#include <stdio.h>
#include <string.h>
#include "aytune.h"
#include "zx.h"

static struct {
    const uint8_t *data, *font;
    uint8_t *memory;
    size_t size;
    int songs, song;
    uint32_t frames, length;        /* length 0: it never ends */
    uint8_t keys;
} ay;

static bool inside(size_t at, size_t n) { return at <= ay.size && n <= ay.size - at; }
static unsigned be16(size_t at) { return inside(at, 2) ? (unsigned)ay.data[at] << 8 | ay.data[at + 1] : 0; }
/* past the file's end if it is broken: inside() is false for that */
static size_t follow(size_t at) { return inside(at, 2) ? (size_t)((int64_t)at + (int16_t)be16(at)) : (size_t)-1 / 2; }

static size_t song_entry(int n) { return follow(18) + (size_t)n * 4; }

bool aytune_active(void) { return ay.data != NULL; }
int aytune_songs(void) { return ay.songs; }
void aytune_close(void) { memset(&ay, 0, sizeof ay); }

void aytune_song(int n)
{
    static const uint8_t each[] = { 0xF3, 0xCD, 0, 0, 0xED, 0x56, 0xFB, 0x76, 0xCD, 0, 0, 0x18, 0xF7 };
    static const uint8_t own[] = { 0xF3, 0xCD, 0, 0, 0xED, 0x5E, 0xFB, 0x76, 0x18, 0xFA };
    const size_t s = follow(song_entry(n) + 2), points = follow(s + 10);
    size_t block = follow(s + 12);
    const unsigned player = be16(points + 4);
    unsigned init = be16(points + 2);
    uint8_t *const low = ay.memory;

    if (!inside(s, 14) || !inside(points, 6)) return;
    ay.song = n;
    ay.frames = 0;
    ay.length = be16(s + 4) ? be16(s + 4) + be16(s + 6) : 0;

    zx_init(ZX_128, ay.memory);
    zx.low_ram = true;
    zx.locked = true;
    zx_map();
    memset(low, 0xC9, 0x100);
    memset(low + 0x100, 0xFF, 0x3F00);
    low[0x38] = 0xFB;                       /* EI, then the RET behind it */
    if (!init) init = be16(block);
    memcpy(low, player ? each : own, player ? sizeof each : sizeof own);
    low[2] = (uint8_t)init;
    low[3] = (uint8_t)(init >> 8);
    if (player) {
        low[9] = (uint8_t)player;
        low[10] = (uint8_t)(player >> 8);
    }
    for (; inside(block, 6) && be16(block); block += 6) {
        const unsigned to = be16(block);
        const size_t from = follow(block + 4);
        size_t len = be16(block + 2);
        if (len > 0x10000 - to) len = 0x10000 - to;
        if (from >= ay.size) continue;
        if (len > ay.size - from) len = ay.size - from;
        for (size_t i = 0; i < len; i++) zx_poke((uint16_t)(to + i), ay.data[from + i]);
    }
    {
        z80_t *const z = &zx.cpu;
        const uint16_t v = (uint16_t)be16(s + 8);
        z->af.w = z->bc.w = z->de.w = z->hl.w = z->ix.w = z->iy.w = v;
        z->af_alt.w = z->bc_alt.w = z->de_alt.w = z->hl_alt.w = v;
        z->i = 3;
        z->sp.w = (uint16_t)be16(points);
        z->pc.w = 0;
    }
}

bool aytune_open(const uint8_t *data, size_t size, uint8_t *memory, const uint8_t *font)
{
    if (size < 20 || memcmp(data, "ZXAYEMUL", 8)) return false;
    ay.data = data;
    ay.size = size;
    ay.memory = memory;
    ay.font = font;
    ay.songs = data[16] + 1;
    if (!inside(song_entry(0), (size_t)ay.songs * 4) || !inside(follow(follow(18) + 2), 14)) {
        aytune_close();
        return false;
    }
    ay.keys = 0;
    aytune_song(data[17] < ay.songs ? data[17] : 0);
    return true;
}

/* ---- what is shown -------------------------------------------------------------- */

static void box(int x, int y, int w, int h, uint8_t colour)     /* x and w in bytes: pairs of pixels */
{
    for (int i = 0; i < h; i++) memset(zx.fb + (y + i) * ZX_STRIDE + x, colour * 0x11, (size_t)w);
}

static void print(int y, uint8_t colour, const char *s, size_t n)
{
    size_t len = 0;
    int x;
    while (len < n && len < 40 && s[len]) len++;
    x = (int)(ZX_STRIDE - len * 4) / 2;
    for (size_t i = 0; i < len; i++, x += 4) {
        const uint8_t c = (uint8_t)s[i], *const g = ay.font + (c >= 32 && c < 128 ? c - 32 : 31) * 8;
        for (int j = 0; j < 8; j++) for (int k = 0; k < 4; k++) {
            const uint8_t bits = (uint8_t)(g[j] << k * 2);
            zx.fb[(y + j) * ZX_STRIDE + x + k] = (uint8_t)((bits & 0x80 ? colour << 4 : 0) | (bits & 0x40 ? colour : 0));
        }
    }
}

static void print_at(int y, uint8_t colour, size_t at)
{
    if (at < ay.size) print(y, colour, (const char *)ay.data + at, ay.size - at);
}

void aytune_frame(void)
{
    static const uint8_t colour[3] = { 10, 12, 13 };
    const uint8_t next = (uint8_t)(!(zx.keys[7] & 1) || !(zx.keys[7] & 8)), back = (uint8_t)!(zx.keys[5] & 1);
    const uint8_t keys = (uint8_t)(next | back << 1), pressed = keys & (uint8_t)~ay.keys;
    const unsigned seconds = ay.frames / 50;
    char s[48];

    if (!ay.data) return;
    box(0, 0, ZX_STRIDE, ZX_H, 0);
    print(56, 14, "AY MUSIC", 8);
    print_at(80, 15, follow(song_entry(ay.song)));
    print_at(100, 7, follow(12));
    print_at(116, 5, follow(14));
    snprintf(s, sizeof s, "%d of %d    %u:%02u", ay.song + 1, ay.songs, seconds / 60, seconds % 60);
    print(140, 14, s, sizeof s);
    for (int i = 0; i < 3; i++) {
        const uint8_t v = sound_ay_reg(0, 8 + i);
        const int h = (v & 16 ? 15 : v & 15) * 4;
        box(58 + i * 22, 228 - h, 16, h, colour[i]);
        box(58 + i * 22, 229, 16, 1, 7);
    }
    print(244, 7, "SPACE next  P back", 40);

    ay.keys = keys;
    ay.frames++;
    if (pressed & 2) aytune_song((ay.song + ay.songs - 1) % ay.songs);
    else if ((pressed & 1) || (ay.length && ay.frames >= ay.length)) aytune_song((ay.song + 1) % ay.songs);
}
