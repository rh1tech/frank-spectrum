/*
 * frank-spectrum: the ULA's picture
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The ULA is behind the CPU: ula_run(t) makes it do what it has done by T-state
 * t, and whatever would change its picture calls that first. Its work comes in
 * units of 8 pixels, 44 a line: 6 of border, 32 of paper, 6 of border. A paper
 * unit is a bitmap byte and then an attribute, fetched a T-state apart, two
 * units one after the other in every 8 T-states.
 */
#include <string.h>
#include "zx.h"

#define UNITS (ZX_W / 8)
#define LEFT  (ZX_BORDER_X / 8)
#define RIGHT (LEFT + 32)

/* 8 pixels of a bitmap byte as nibbles of ones, in the order of memory */
static uint32_t spread[256];

static void make_spread(void)
{
    for (int v = 0; v < 256; v++) {
        uint8_t b[4];
        for (int i = 0; i < 4; i++)
            b[i] = (uint8_t)((v << (2 * i) & 0x80 ? 0xF0 : 0) | (v << (2 * i) & 0x40 ? 0x0F : 0));
        memcpy(&spread[v], b, 4);
    }
}

/* when the unit to come is due */
ZX_FAST static void schedule(void)
{
    const zx_model_t *const m = zx.model;
    const int row = (zx.line - ZX_BORDER_Y) * m->line_t + zx.late, u = zx.unit - LEFT;

    if (u >= 0 && u < 32) zx.unit_t = m->fetch_t + row + (m->single ? u * 4 : (u >> 1) * 8 + (u & 1) * 2);
    else zx.unit_t = m->paper_t + row + u * 4;
}

ZX_FAST void ula_frame_start(void)
{
    if (!spread[255]) make_spread();
    zx.line = zx.unit = 0;
    zx.bitmap = -1;
    zx.snow = SNOW_NONE;
    schedule();
}

static inline unsigned bitmap_at(unsigned y, unsigned x)
{
    return (y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2 | x;
}

/* what the ULA gets when it reads a cell's bitmap byte or its attribute */
static inline uint8_t cell(unsigned y, unsigned x, bool attribute)
{
    const uint8_t *bank = zx.screen;
    unsigned a;

    if (zx.snow == SNOW_TWICE && x == (unsigned)zx.snow_x + 1 && y == (unsigned)zx.snow_y) x--;
    /* the SCLD: bit 0, the second screen; bit 1, its bitmap instead of attributes */
    if (zx.mode) a = attribute && zx.mode & 2 ? 0x2000 + bitmap_at(y, x)
                                              : (zx.mode & 1) * 0x2000u + (attribute ? 0x1800 + (y >> 3) * 32 + x : bitmap_at(y, x));
    else a = attribute ? 0x1800 + (y >> 3) * 32 + x : bitmap_at(y, x);
    if (zx.snow == SNOW_R && x == (unsigned)zx.snow_x && y == (unsigned)zx.snow_y) {
        a = (a & ~0x7Fu) | zx.snow_r;
        bank = zx.snow_bank;
    }
    return bank[a];
}

/*
 * The refresh of an opcode fetch lies on T3 and T4 and has the RAM's column address
 * lines. With G the first T-state of 8 that the ULA holds the CPU for (Weiv's
 * measurements, filmed on real machines):
 *   a fetch from G - 1: bits 0 to 6 of the first cell's two addresses are R's;
 *   a fetch from G + 1: the second cell is not read, the first shows twice.
 */
ZX_FAST void ula_snow(int t)
{
    const zx_model_t *const m = zx.model;
    const unsigned u = (unsigned)(t - m->contend_t - zx.late + 1), x = u % m->line_t;
    const unsigned bank = zx.cpu.i >> 6 == 1 ? 5 : zx.p7ffd & 7;

    if (u >= 192u * m->line_t || x >= 128 || (x & 5)) return;
    ula_run(t);                         /* the last one's cells are behind the ULA now */
    zx.snow = x & 2 ? SNOW_TWICE : SNOW_R;
    zx.snow_y = (int)(u / m->line_t);
    zx.snow_x = (int)(x >> 3) * 2;
    zx.snow_r = zx.cpu.r & 0x7F;
    zx.snow_bank = zx_ram[(bank & 4) | (zx.screen == zx_ram[7] ? 2 : 0) | 1];
}

/* ink, and paper in the high nibble, of the whole screen in 512 across */
static inline unsigned hires_colours(void)
{
    const unsigned ink = zx.dec >> 3 & 7;
    return 8 | ink | (15 - ink) << 4;
}

static inline unsigned border(void) { return zx.mode & 4 && zx.mode < MODE_16 ? hires_colours() >> 4 : zx.fe & 7u; }

/* Pentagon 1024: two pixels a byte, in the order of an attribute's ink and paper; the bytes of a
 * cell are in the bank before the screen's and in the screen's, then the same 8 KB up */
static uint32_t cell_16(unsigned y, unsigned x)
{
    const unsigned a = bitmap_at(y, x);
    const uint8_t v[4] = { zx.screen2[a], zx.screen[a], zx.screen2[a + 0x2000], zx.screen[a + 0x2000] };
    uint32_t out = 0;
    for (int i = 0; i < 4; i++) {
        const unsigned left = (v[i] & 7u) | (v[i] >> 3 & 8), right = (v[i] >> 3 & 7u) | (v[i] >> 4 & 8);
        out |= (left << 4 | right) << 8 * i;
    }
    return out;
}

ZX_FAST void ula_run(int t)
{
    const int step = zx.model->border_step;
    const bool timex = zx.model->paging == PAGING_TIMEX || zx.extras & EXTRA_ULAPLUS;

    while (zx.line < ZX_H) {
        uint8_t *const out = zx.fb + zx.line * ZX_STRIDE + zx.unit * 4;
        uint32_t *const hires = (uint32_t *)(void *)(zx.fb + ZX_PICTURE) + zx.line * 2;

        if (timex && !zx.unit) hires[0] = hires[1] = 0;

        if (zx.unit >= LEFT && zx.unit < RIGHT) {
            const unsigned y = (unsigned)(zx.line - ZX_BORDER_Y), x = (unsigned)(zx.unit - LEFT);
            if (y < 192) {
                uint32_t ink, paper, mask;
                unsigned a;

                if (zx.bitmap < 0) {
                    if (zx.unit_t >= t) return;
                    zx.bitmap = cell(y, x, false);
                }
                if (zx.unit_t + 1 >= t) return;         /* its attribute is not read yet */
                a = cell(y, x, true);
                if (zx.mode & (MODE_16 | 4)) {
                    if (zx.mode == MODE_16) mask = cell_16(y, x);
                    else {
                        mask = (uint32_t)zx.bitmap | a << 8 | hires_colours() << 16 | (zx.plus_on ? 2u << 24 : 0);
                        hires[zx.unit >> 5] |= 1u << (zx.unit & 31);
                    }
                    memcpy(out, &mask, 4);
                    zx.bitmap = -1;
                    goto next;
                }
                if (zx.plus_on) {
                    mask = (uint32_t)zx.bitmap | a << 16 | 1u << 24;
                    hires[zx.unit >> 5] |= 1u << (zx.unit & 31);
                    memcpy(out, &mask, 4);
                    zx.bitmap = -1;
                    goto next;
                }
                mask = spread[zx.bitmap];
                if (a & zx.flash & 0x80) mask = ~mask;
                ink = ((a & 7) | (a >> 3 & 8)) * 0x11111111u;
                paper = (a >> 3 & 15) * 0x11111111u;
                mask = (ink & mask) | (paper & ~mask);
                memcpy(out, &mask, 4);
                zx.bitmap = -1;
                goto next;
            }
            /* above and below the paper these are border as well */
            zx.unit_t = zx.model->paper_t + (zx.line - ZX_BORDER_Y) * zx.model->line_t + zx.late + (int)x * 4;
        }
        if (step == 4 || zx.plus_on) {
            if (zx.unit_t >= t) return;
            uint32_t c = border() * 0x11111111u;
            if (zx.plus_on) {       /* a paper of the first 16; in 512 across the screen's */
                c = zx.mode & 4 && zx.mode < MODE_16 ? hires_colours() << 16 | 2u << 24 : (zx.fe & 7u) << 19 | 1u << 24;
                hires[zx.unit >> 5] |= 1u << (zx.unit & 31);
            }
            memcpy(out, &c, 4);
            zx.bitmap = -1;
        } else {                                        /* a colour every T-state, 2 pixels */
            if (zx.bitmap < 0) zx.bitmap = 0;           /* here: how many of the 4 are done */
            for (; zx.bitmap < 4; zx.bitmap++) {
                if (zx.unit_t + zx.bitmap >= t) return;
                out[zx.bitmap] = (uint8_t)((zx.fe & 7) * 0x11);
            }
            zx.bitmap = -1;
        }
next:
        if (++zx.unit == UNITS) {
            zx.unit = 0;
            zx.line++;
        }
        schedule();
    }
}

ZX_FAST uint8_t ula_floating(int t)
{
    const zx_model_t *const m = zx.model;
    int y, x;

    t -= m->fetch_t + zx.late;
    if (!m->floating_bus || t < 0) return 0xFF;
    y = t / m->line_t;
    x = t % m->line_t;
    if (y >= 192 || x >= 128 || (x & 7) > 3) return 0xFF;
    {
        const unsigned column = (unsigned)((x >> 3) * 2 + (x >> 1 & 1));
        return cell((unsigned)y, column, x & 1);
    }
}

/* it reads in the same rhythm, but its bus keeps what came last, from memory it shares too;
 * in the one T-state after a line's last cell there is the next one's bitmap. Bit 0 is always 1. */
ZX_FAST uint8_t ula_gate_array(int t)
{
    const zx_model_t *const m = zx.model;
    int u = t - m->fetch_t, y, x, last;
    unsigned column;

    if (u < 0 || u >= 192 * m->line_t) {    /* below the paper, and above the next frame's */
        y = 191;
        x = 131;
        last = m->fetch_t + 191 * m->line_t + 123 - (u < 0 ? (int)zx.frame_t : 0);
    } else {
        y = u / m->line_t;
        x = u % m->line_t;
        if (x == 128) return zx.screen[bitmap_at((unsigned)y, 0) + 32] | 1;
        if (x > 123) x = 123;
        else if ((x & 7) > 3) x = (x & ~7) + 3;
        last = m->fetch_t + y * m->line_t + x;
    }
    if (zx.bus_t > last && zx.bus_t <= t) return zx.bus | 1;
    if (x > 123) x = 123;
    column = (unsigned)((x >> 3) * 2 + (x >> 1 & 1));
    return cell((unsigned)y, column, x & 1) | 1;
}

ZX_FAST uint8_t ula_attribute(int t)
{
    const zx_model_t *const m = zx.model;
    const int u = t + 4 - m->paper_t;

    if (u < 0 || u >= 192 * m->line_t || u % m->line_t >= 128) return 0xFF;
    return cell((unsigned)(u / m->line_t), (unsigned)(u % m->line_t) >> 2, true);
}

int zx_pixel(const uint8_t *fb, int x, int y)
{
    const int at = x >> 1, unit = at >> 3;
    const uint8_t *const u = fb + y * ZX_STRIDE + unit * 4, *const hires = fb + ZX_PICTURE + y * 8;
    if (!(hires[unit >> 3] >> (unit & 7) & 1)) return at & 1 ? u[(at & 7) >> 1] & 15 : u[(at & 7) >> 1] >> 4;
    if (u[3] == 1) return 16 + (u[2] >> 6) * 16 + (u[0] << (at & 7) & 0x80 ? u[2] & 7 : 8 + (u[2] >> 3 & 7));
    return ((u[0] << 8 | u[1]) >> (15 - (x & 15)) & 1 ? u[2] & 15 : u[2] >> 4) + (u[3] ? 32 : 0);   /* ULAplus: 24 to 31 of its 64 */
}

int zx_plus_near(int i)
{
    const unsigned c = zx.plus_rgb[i & 63];
    int best = 0, least = 9999;
    for (int k = 0; k < 16; k++) {
        const int v = k & 8 ? 15 : 12, r = (int)(c >> 8) - (k & 2 ? v : 0), g = (int)(c >> 4 & 15) - (k & 4 ? v : 0), b = (int)(c & 15) - (k & 1 ? v : 0);
        const int far = r * r * 3 + g * g * 4 + b * b * 2;
        if (far < least) { least = far; best = k; }
    }
    return best;
}

/* 8 pixels of one or two colours as a bitmap and those; -1: there are more */
static inline int32_t two(uint32_t px)
{
    const uint32_t first = px >> 4 & 15, x = px ^ first * 0x11111111u;
    uint32_t m = (x | x >> 1 | x >> 2 | x >> 3) & 0x11111111u, other;
    if (!x) return (int32_t)(first * 0x11 << 8);
    other = x >> __builtin_ctz(m) & 15;
    if (x != m * other) return -1;
    m = __builtin_bswap32(m);                       /* from the left: bits 28, 24 ... 0 */
    m = (m | m >> 3) & 0x03030303u;
    m = (m | m >> 6) & 0x000F000Fu;
    m = (m | m >> 12) & 0xFF;
    return (int32_t)(m | (first | (first ^ other) << 4) << 8);
}

void zx_mix(uint8_t *fb, const uint8_t *last, bool was)
{
    for (int y = 0; y < ZX_H; y++) {
        uint32_t *const now = (uint32_t *)(void *)(fb + y * ZX_STRIDE), *const marks = (uint32_t *)(void *)(fb + ZX_PICTURE) + y * 2;
        const uint32_t *const then = (const uint32_t *)(const void *)(last + y * ZX_STRIDE),
                       *const marked = (const uint32_t *)(const void *)(last + ZX_PICTURE) + y * 2;
        uint32_t mark[2] = { 0, 0 };
        for (int u = 0; u < UNITS; u++) {
            int32_t a, b;
            if (was && marked[u >> 5] >> (u & 31) & 1) a = (int32_t)((then[u] >> 8 & 0xFF) | (then[u] >> 16 & 0xFF00));
            else if (then[u] == now[u]) continue;
            else a = two(then[u]);
            b = two(now[u]);
            if (a < 0 || b < 0 || a == b) continue;
            now[u] = ((uint32_t)a & 0xFF) | ((uint32_t)b & 0xFF) << 8 | ((uint32_t)a >> 8) << 16 | ((uint32_t)b >> 8) << 24;
            mark[u >> 5] |= 1u << (u & 31);
        }
        marks[0] = mark[0];
        marks[1] = mark[1];
    }
}

int zx_mixed_pixel(const uint8_t *fb, int x, int y)
{
    const int unit = x >> 3;
    const uint8_t *const u = fb + y * ZX_STRIDE + unit * 4;
    if (!(fb[ZX_PICTURE + y * 8 + (unit >> 3)] >> (unit & 7) & 1)) return x & 1 ? u[(x & 7) >> 1] & 15 : u[(x & 7) >> 1] >> 4;
    return u[1] << (x & 7) & 0x80 ? u[3] >> 4 : u[3] & 15;
}

void zx_unmix(uint8_t *fb)
{
    for (int y = 0; y < ZX_H; y++) for (int unit = 0; unit < UNITS; unit++) {
        uint8_t px[4], *const mark = fb + ZX_PICTURE + y * 8 + (unit >> 3);
        if (!(*mark >> (unit & 7) & 1)) continue;
        for (int i = 0; i < 4; i++) px[i] = (uint8_t)(zx_mixed_pixel(fb, unit * 8 + i * 2, y) << 4 | zx_mixed_pixel(fb, unit * 8 + i * 2 + 1, y));
        memcpy(fb + y * ZX_STRIDE + unit * 4, px, 4);
        *mark &= (uint8_t)~(1 << (unit & 7));
    }
}
