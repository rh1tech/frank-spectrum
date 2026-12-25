/*
 * frank-spectrum: snapshots, SZX (ZX-State 1.5), in and out
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What the format has no place for is in a block of our own, FRNK, which others pass over:
 * with it a machine goes on to the T-state as if it had not been saved.
 */
#include <string.h>
#include "inflate.h"
#include "snapshot.h"
#include "szx.h"
#include "zx.h"

static uint16_t w16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t w32(const uint8_t *p) { return w16(p) | (uint32_t)w16(p + 2) << 16; }

uint8_t *szx_if2;

static const int8_t models[] = { ZX_48, ZX_48, ZX_128, ZX_PLUS2, ZX_PLUS2A, ZX_PLUS3, ZX_PLUS3, ZX_PENTAGON, ZX_TC2048, ZX_TC2068,
                                 ZX_SCORPION, -1, ZX_TC2068, ZX_PENTAGON512, ZX_PENTAGON1024, -1, ZX_128 };

/* the next block: its data and length; NULL: there is none, or not all of it */
static const uint8_t *next(const uint8_t **at, const uint8_t *end, const char id[4], uint32_t *n)
{
    while (end - *at >= 8) {
        const uint8_t *const b = *at;
        const uint32_t size = w32(b + 4);
        if (size > (size_t)(end - b) - 8) return NULL;
        *at = b + 8 + size;
        if (id && memcmp(b, id, 4)) continue;
        *n = size;
        return b + 8;
    }
    return NULL;
}

static bool is_szx(const uint8_t *d, size_t size) { return size >= 8 && !memcmp(d, "ZXST", 4); }

int szx_model(const uint8_t *d, size_t size)
{
    const uint8_t *at = d + 8, *b;
    uint32_t n;
    if (!is_szx(d, size)) return -1;
    if ((b = next(&at, d + size, "FRNK", &n)) && n >= 12) for (int i = 0; i < ZX_MODELS; i++) if (!strncmp((const char *)b, zx_models[i].id, 12)) return i;
    return d[6] < sizeof models ? models[d[6]] : -1;
}

bool szx_load(const uint8_t *d, size_t size)
{
    z80_t *const c = &zx.cpu;
    const uint8_t *const end = d + size, *at = d + 8, *b, *ours = NULL;
    uint32_t n, ours_n = 0;
    bool cpu = false;

    zx_set_late(d[7] & 1);
    while (end - at >= 8) {
        const uint8_t *const id = at;
        if (!(b = next(&at, end, NULL, &n))) break;
#define IS(name, least) (!memcmp(id, name, 4) && n >= (least))
        if (IS("Z80R", 34)) {
            c->af.w = w16(b); c->bc.w = w16(b + 2); c->de.w = w16(b + 4); c->hl.w = w16(b + 6);
            c->af_alt.w = w16(b + 8); c->bc_alt.w = w16(b + 10); c->de_alt.w = w16(b + 12); c->hl_alt.w = w16(b + 14);
            c->ix.w = w16(b + 16); c->iy.w = w16(b + 18); c->sp.w = w16(b + 20); c->pc.w = w16(b + 22);
            c->i = b[24]; c->r = b[25];
            c->state = (uint8_t)((b[26] ? Z80_IFF1 : 0) | (b[27] ? Z80_IFF2 : 0) | (b[34] & 1 && n > 34 ? Z80_SHIELD : 0));
            c->im = b[28] > 2 ? 1 : b[28];
            if (w32(b + 29) < zx.frame_t) zx.t = (int)w32(b + 29);
            if (n >= 37) { c->q = b[34] >> 2 & 1; c->wz.w = w16(b + 35); }
            cpu = true;
        } else if (IS("SPCR", 4)) {
            zx.fe = (uint8_t)((b[3] & 0xF8) | (b[0] & 7));
            if (zx.model->paging == PAGING_1024) zx.eff7 = b[2];
            else if (zx.model->paging == PAGING_SCORPION || zx.model->paging == PAGING_PLUS3) zx_page2(b[2]);
            if (zx.model->paged) zx_page(b[1]);
        } else if (IS("RAMP", 4)) {
            uint8_t *const to = b[2] < zx.model->ram_banks ? zx_bank(b[2]) : NULL;
            if (!to) continue;
            if (b[0] & 1) { if (inflate_zlib(to, 16384, b + 3, n - 3) != 16384) return false; }
            else if (n >= 3 + 16384) memcpy(to, b + 3, 16384);
            else return false;
        } else if (IS("AY\0\0", 18) && (zx.model->paged || zx.model->ay_hz)) {
            for (int i = 0; i < 16; i++) {
                sound_ay_write(0, 0xFFFD, (uint8_t)i);
                sound_ay_write(0, 0xBFFD, b[2 + i]);
            }
            sound_ay_write(0, 0xFFFD, b[1]);
        } else if (IS("KEYB", 4)) zx.issue2 = b[0] & 1;
        else if (IS("SCLD", 2)) { zx.hsr = b[0]; zx.dec = b[1]; }
        else if (IS("PLTT", 66)) {
            zx.extras |= EXTRA_ULAPLUS;
            for (int i = 0; i < 64; i++) { extra_out(0xBF3B, (uint8_t)i, 0); extra_out(0xFF3B, b[2 + i], 0); }
            zx.plus_reg = b[1];
            zx.plus_on = b[0] & 1;
        } else if (IS("IF2R", 4) && szx_if2) {
            if (inflate_zlib(szx_if2, 16384, b + 4, n - 4) == 16384) zx.if2 = szx_if2;
        } else if (IS("B128", 4)) zx.dos = zx.trdos && b[0] & 4;
        else if (IS("FRNK", 32)) { ours = b; ours_n = n; }
#undef IS
    }
    if (ours) {
        size_t have;
        void *const f = fdc_memory(&have);
        const uint8_t *const o = ours + 12;
        zx.eff7 = o[0]; zx.plane = zx.profrom ? o[1] & 3 : 0; zx.fast = o[2]; zx.flash = o[3] ? 0xFF : 0;
        zx.locked = o[4]; zx.p7ffd = o[5]; zx.p1ffd = o[6];
        zx.frames = w32(o + 8);
        zx.dos = zx.trdos && o[7];
        if (ours_n >= 32 + 34 && zx.model->paged) {     /* both chips, then which one, and its register */
            const uint8_t *const a = ours + 32;
            for (int k = 0; k < 2; k++) {
                sound_ay_write(0, 0xFFFD, k ? 0xFE : 0xFF);
                for (int i = 0; i < 16; i++) {
                    sound_ay_write(0, 0xFFFD, (uint8_t)i);
                    sound_ay_write(0, 0xBFFD, a[k * 16 + i]);
                }
            }
            sound_ay_write(0, 0xFFFD, a[32] ? 0xFE : 0xFF);
            sound_ay_write(0, 0xFFFD, a[33]);
        }
        if (zx.trdos && ours_n == 32 + 34 + have) memcpy(f, ours + 66, have);
    }
    zx_map();
    return cpu;
}

/* ---- out ---- */

static bool (*put)(const void *data, size_t n);
static bool ok;

static void out(const void *p, size_t n) { ok = ok && put(p, n); }
static void head(const char id[4], uint32_t n)
{
    const uint8_t h[8] = { (uint8_t)id[0], (uint8_t)id[1], (uint8_t)id[2], (uint8_t)id[3], (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24) };
    out(h, 8);
}
static void set16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void set32(uint8_t *p, uint32_t v) { set16(p, (uint16_t)v); set16(p + 2, (uint16_t)(v >> 16)); }

bool szx_save(int model, bool (*to)(const void *data, size_t n))
{
    static const uint8_t ids[ZX_MODELS] = { [ZX_48] = 1, [ZX_128] = 2, [ZX_PLUS2] = 3, [ZX_PLUS2A] = 4, [ZX_PLUS3] = 5, [ZX_PENTAGON] = 7,
        [ZX_PENTAGON512] = 13, [ZX_PENTAGON1024] = 14, [ZX_SCORPION] = 10, [ZX_SCORPIONTP] = 10, [ZX_TC2048] = 8, [ZX_TC2068] = 9 };
    const z80_t *const c = &zx.cpu;
    const bool halted = c->state & Z80_HALTED, paged = zx.model->paged;
    uint8_t b[66];
    size_t have;
    const void *const f = fdc_memory(&have);

    put = to;
    ok = true;
    memcpy(b, "ZXST\1\5", 6);
    b[6] = ids[model];
    b[7] = zx.late;
    out(b, 8);
    head("CRTR", 36);
    memset(b, 0, 36);
    memcpy(b, "frank-spectrum", 14);
    out(b, 36);

    head("Z80R", 37);
    set16(b, c->af.w); set16(b + 2, c->bc.w); set16(b + 4, c->de.w); set16(b + 6, c->hl.w);
    set16(b + 8, c->af_alt.w); set16(b + 10, c->bc_alt.w); set16(b + 12, c->de_alt.w); set16(b + 14, c->hl_alt.w);
    set16(b + 16, c->ix.w); set16(b + 18, c->iy.w); set16(b + 20, c->sp.w);
    set16(b + 22, (uint16_t)(c->pc.w - halted));        /* the HALT itself: it is only done once more */
    b[24] = c->i; b[25] = c->r; b[26] = !!(c->state & Z80_IFF1); b[27] = !!(c->state & Z80_IFF2); b[28] = c->im;
    set32(b + 29, (uint32_t)zx.t);
    b[33] = 0;
    b[34] = (uint8_t)((c->state & Z80_SHIELD ? 1 : 0) | (halted ? 2 : 0) | (c->q ? 4 : 0));
    set16(b + 35, c->wz.w);
    out(b, 37);

    head("SPCR", 8);
    memset(b, 0, 8);
    b[0] = zx.fe & 7; b[1] = zx.p7ffd; b[2] = zx.model->paging == PAGING_1024 ? zx.eff7 : zx.p1ffd; b[3] = zx.fe;
    out(b, 8);
    if (paged || zx.model->ay_hz) {
        head("AY\0\0", 18);
        b[0] = 0; b[1] = (uint8_t)sound_ay_selected();
        for (int i = 0; i < 16; i++) b[2 + i] = sound_ay_reg(sound_ay_chip(), i);
        out(b, 18);
    }
    head("KEYB", 5);
    memset(b, 0, 5);
    b[0] = zx.issue2;
    out(b, 5);
    if (zx.extras & EXTRA_ULAPLUS) {
        head("PLTT", 66);
        b[0] = zx.plus_on; b[1] = zx.plus_reg;
        out(b, 2);
        out(zx.plus, 64);
    }
    if (zx.if2) {
        /* zlib, in stored blocks: 32 KB is the most of one */
        static const uint8_t start[7] = { 0x78, 0x01, 0x01, 0x00, 0x40, 0xFF, 0xBF };
        uint32_t lo = 1, hi = 0;
        for (int i = 0; i < 16384; i++) { lo = (lo + zx.if2[i]) % 65521; hi = (hi + lo) % 65521; }
        head("IF2R", 4 + 7 + 16384 + 4);
        set32(b, 7 + 16384 + 4);
        out(b, 4);
        out(start, 7);
        out(zx.if2, 16384);
        b[0] = (uint8_t)(hi >> 8); b[1] = (uint8_t)hi; b[2] = (uint8_t)(lo >> 8); b[3] = (uint8_t)lo;
        out(b, 4);
    }
    if (zx.model->paging == PAGING_TIMEX) { head("SCLD", 2); b[0] = zx.hsr; b[1] = zx.dec; out(b, 2); }

    head("FRNK", (uint32_t)(66 + have));
    memset(b, 0, sizeof b);
    strncpy((char *)b, zx_models[model].id, 12);
    b[12] = zx.eff7; b[13] = zx.plane; b[14] = zx.fast; b[15] = zx.flash != 0; b[16] = zx.locked; b[17] = zx.p7ffd; b[18] = zx.p1ffd; b[19] = zx.dos;
    set32(b + 20, zx.frames);
    for (int i = 0; i < 32; i++) b[32 + i] = sound_ay_reg(i >> 4, i & 15);
    b[64] = (uint8_t)sound_ay_chip(); b[65] = (uint8_t)sound_ay_selected();
    out(b, 66);
    out(f, have);

    for (unsigned i = 0; ok && i < zx.model->ram_banks; i++) {
        if (!paged && i != 0 && i != 2 && i != 5) continue;
        head("RAMP", 3 + 16384);
        b[0] = b[1] = 0; b[2] = (uint8_t)i;
        out(b, 3);
        out(zx_bank(i), 16384);
    }
    return ok;
}
