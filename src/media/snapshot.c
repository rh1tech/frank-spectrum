/*
 * frank-spectrum: snapshots, SNA and Z80
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>
#include <strings.h>
#include "snapshot.h"
#include "szx.h"
#include "zx.h"

static uint16_t w(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static bool is_sna(const char *name)
{
    const char *const dot = strrchr(name, '.');
    return dot && !strcasecmp(dot, ".sna");
}

static int z80_model(const uint8_t *d, size_t size)
{
    if (size < 30) return -1;
    if (w(d + 6)) return ZX_48;
    if (size < 32) return -1;
    {
        const unsigned extra = w(d + 30), hw = d[34];
        if ((extra != 23 && extra != 54 && extra != 55) || size < 32 + extra) return -1;
        if (hw == 9) return ZX_PENTAGON;
        if (hw == 10) return ZX_SCORPION;
        if (hw == 12) return ZX_PLUS2;
        if (hw == 13) return ZX_PLUS2A;
        if (hw == 14) return ZX_TC2048;
        if (hw == 15) return ZX_TC2068;
        if (hw == 7 || hw == 8) return ZX_PLUS3;
        if (hw < (extra == 23 ? 3u : 4u)) return hw == 2 ? -1 : ZX_48;
        if (hw <= (extra == 23 ? 4u : 6u)) return ZX_128;
        return -1;
    }
}

int snapshot_model(const char *name, const uint8_t *d, size_t size)
{
    if (size > 8 && !memcmp(d, "ZXST", 4)) return szx_model(d, size);
    if (!is_sna(name)) return z80_model(d, size);
    if (size == 49179) return ZX_48;
    /* the 128's has nothing that tells it from a Pentagon's */
    return size == 131103 || size == 147487 ? ZX_128 : -1;
}

static void set_iff(bool iff1, bool iff2, int im)
{
    zx.cpu.state = (uint8_t)((iff1 ? Z80_IFF1 : 0) | (iff2 ? Z80_IFF2 : 0));
    zx.cpu.im = (uint8_t)im;
}

static bool sna(const uint8_t *d, size_t size)
{
    z80_t *const c = &zx.cpu;

    c->i = d[0];
    c->hl_alt.w = w(d + 1); c->de_alt.w = w(d + 3); c->bc_alt.w = w(d + 5); c->af_alt.w = w(d + 7);
    c->hl.w = w(d + 9); c->de.w = w(d + 11); c->bc.w = w(d + 13);
    c->iy.w = w(d + 15); c->ix.w = w(d + 17);
    set_iff(d[19] & 4, d[19] & 4, d[25] > 2 ? 1 : d[25]);
    c->r = d[20];
    c->af.w = w(d + 21);
    c->sp.w = w(d + 23);
    zx.fe = d[26] & 7;
    d += 27;
    if (size == 49179) {
        memcpy(zx_ram[5], d, 16384);
        memcpy(zx_ram[2], d + 16384, 16384);
        memcpy(zx_ram[0], d + 32768, 16384);
        c->pc.w = (uint16_t)(zx_peek(c->sp.w) | zx_peek((uint16_t)(c->sp.w + 1)) << 8);
        c->sp.w = (uint16_t)(c->sp.w + 2);
        return true;
    }
    {
        const uint8_t *const more = d + 49152, page = more[2], top = page & 7;
        const uint8_t *p = more + 4;
        memcpy(zx_ram[5], d, 16384);
        memcpy(zx_ram[2], d + 16384, 16384);
        memcpy(zx_ram[top], d + 32768, 16384);
        for (int i = 0; i < 8; i++) {
            if (i == 5 || i == 2 || i == top) continue;
            memcpy(zx_ram[i], p, 16384);
            p += 16384;
        }
        c->pc.w = w(more);
        zx_page(page);
    }
    return true;
}

/* ED ED n v is n times v; NULL: the data ends too early or is too long */
static const uint8_t *unpack(const uint8_t *p, const uint8_t *end, uint8_t *(*at)(unsigned), unsigned n)
{
    for (unsigned i = 0; i < n;) {
        if (p >= end) return NULL;
        if (end - p >= 4 && p[0] == 0xED && p[1] == 0xED) {
            unsigned count = p[2];
            if (i + count > n) return NULL;
            while (count--) *at(i++) = p[3];
            p += 4;
        } else *at(i++) = *p++;
    }
    return p;
}

static uint8_t *in_48(unsigned i) { static const uint8_t bank[3] = { 5, 2, 0 }; return &zx_ram[bank[i >> 14]][i & 0x3FFF]; }
static uint8_t *bank_to;
static uint8_t *in_bank(unsigned i) { return bank_to + i; }

static bool z80(const uint8_t *d, size_t size)
{
    z80_t *const c = &zx.cpu;
    const uint8_t *const end = d + size;
    const uint8_t flags = d[12] == 0xFF ? 1 : d[12];
    const uint8_t *p = d + 30;

    c->af.hi = d[0]; c->af.lo = d[1];
    c->bc.w = w(d + 2); c->hl.w = w(d + 4); c->pc.w = w(d + 6); c->sp.w = w(d + 8);
    c->i = d[10]; c->r = (uint8_t)((d[11] & 0x7F) | flags << 7);
    zx.fe = flags >> 1 & 7;
    c->de.w = w(d + 13); c->bc_alt.w = w(d + 15); c->de_alt.w = w(d + 17); c->hl_alt.w = w(d + 19);
    c->af_alt.hi = d[21]; c->af_alt.lo = d[22];
    c->iy.w = w(d + 23); c->ix.w = w(d + 25);
    set_iff(d[27], d[28], (d[29] & 3) == 3 ? 1 : d[29] & 3);
    zx.issue2 = d[29] & 4;
    if (c->pc.w) {
        if (flags & 0x20) return unpack(p, end, in_48, 49152) != NULL;
        for (unsigned i = 0; i < 49152; i++) {
            if (p >= end) return false;
            *in_48(i) = *p++;
        }
        return true;
    }
    {
        const unsigned extra = w(d + 30);
        const bool paged = zx.model->paged, timex = zx.model->paging == PAGING_TIMEX;
        c->pc.w = w(d + 32);
        if (extra >= 54) {
            /* T-states: a counter that goes down, in quarters of a frame */
            const int quarter = (int)zx.frame_t / 4, t = ((d[57] + 1) % 4 + 1) * quarter - (w(d + 55) + 1);
            zx.t = t >= 0 && t < (int)zx.frame_t ? t : 0;
        }
        if (paged) {
            for (int i = 0; i < 16; i++) {
                sound_ay_write(0, 0xFFFD, (uint8_t)i);
                sound_ay_write(0, 0xBFFD, d[39 + i]);
            }
            sound_ay_write(0, 0xFFFD, d[38]);
        }
        for (p = d + 32 + extra; end - p >= 3;) {
            const unsigned length = w(p), page = p[2];
            const int bank = paged ? (page >= 3 && page < 3u + zx.model->ram_banks ? (int)page - 3 : -1)
                                   : page == 4 ? 2 : page == 5 ? 0 : page == 8 ? 5 : -1;
            p += 3;
            if ((size_t)(end - p) < (length == 0xFFFF ? 16384u : length)) return false;
            if (bank >= 0) {
                bank_to = zx_bank((unsigned)bank);
                if (length == 0xFFFF) memcpy(bank_to, p, 16384);
                else if (!unpack(p, p + length, in_bank, 16384)) return false;
            }
            p += length == 0xFFFF ? 16384 : length;
        }
        if (extra == 55) zx_page2(d[86]);
        if (paged) zx_page(d[35]);
        if (timex) {
            zx.hsr = d[35];
            zx.dec = d[36];
        }
    }
    return true;
}

bool snapshot_load(const char *name, const uint8_t *data, size_t size)
{
    bool ok;
    if (snapshot_model(name, data, size) < 0) return false;
    ok = size > 8 && !memcmp(data, "ZXST", 4) ? szx_load(data, size) : is_sna(name) ? sna(data, size) : z80(data, size);
    zx_map();
    ula_frame_start();
    return ok;
}
