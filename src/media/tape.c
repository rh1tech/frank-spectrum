/*
 * frank-spectrum: the tape, as levels at the EAR input
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nothing runs by itself: when the CPU reads EAR, the tape catches up with the
 * time that has passed. Every format is taken apart into the same few kinds of
 * parts, a block of the file at a time; a part gives one pulse after the other:
 * a level and its length in T-states.
 *
 * Formats: TZX 1.20, PZX 1.0, CSW 1.01 and 2.00, and TAP. tapefile_next() has seen that a
 * block is all there; what is said inside it is looked at here.
 */
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "inflate.h"
#include "tape.h"
#include "tapefile.h"
#include "zx.h"

enum { MS = 3500 };

/* the parts; `same`: the level is the last one's, not the other one */
enum { TONE,            /* count pulses of len[0] */
       TWO,             /* len[0], len[1] */
       WORDS,           /* count pulses, their lengths at p */
       RLE,             /* PZX: words at p up to end */
       BITS,            /* count bits at p, a bit's pulses are sym[bit] */
       SAMPLES,         /* count bits at p, each a level for len[0] */
       RUNS,            /* CSW: bytes at p up to end */
       QUIET,           /* len[0] ms: 1 of the other level, the rest low */
       HOLD,            /* wide T-states of the level */
       SYMBOLS,         /* TZX #19: count symbols by the table, bits or runs */
       STOP };
typedef struct {
    uint8_t kind, level;                    /* level: 0, 1 to begin with; 2: as it comes */
    uint8_t n[2];                           /* BITS: pulses of a 0, of a 1 */
    uint8_t per, width;                     /* SYMBOLS: pulses in the table's, bits for one; n[1] is 0 for runs */
    uint16_t len[2];
    uint32_t count, wide;
    const uint8_t *p, *end;
    const uint8_t *sym[2];                  /* their lengths; NULL: all are len[bit] */
} part_t;

static struct {
    const uint8_t *data;
    size_t size, block;                     /* block: the file's next one */
    int format;
    size_t loop, back;                      /* TZX: where a loop begins, a call came from */
    unsigned loops, call;
    part_t part[6];
    int parts, now;                         /* how many, which */
    uint32_t done;                          /* of its count */
    unsigned sub;                           /* a pulse in a bit or symbol, runs to go */
    uint32_t rest;                          /* CSW: of a T-state */
    size_t playing_block;
    uint8_t *packed;                        /* what was inflated for this block */

    int64_t edge;                           /* the time of the next change of the level */
    uint8_t level, next;                    /* now; the next pulse's */
    bool over;                              /* that was the end */
    bool playing, stopped;                  /* by itself, with more to come */
    unsigned reads, quiet;                  /* of EAR in this frame; frames with next to none */
} tape;

static int64_t clock_at(int t) { return (int64_t)zx.frames * zx.frame_t + t; }

/* ---- a block's parts ---------------------------------------------------------------------- */

static part_t *add(int kind, uint32_t count)
{
    part_t *const p = &tape.part[tape.parts++];
    memset(p, 0, sizeof *p);
    p->kind = (uint8_t)kind;
    p->count = count;
    p->level = 2;
    return p;
}

static void add_tone(unsigned len, uint32_t count) { if (count) add(TONE, count)->len[0] = (uint16_t)len; }
static void add_pause(unsigned ms) { if (ms) add(QUIET, 1)->len[0] = (uint16_t)ms; }
static void add_two(unsigned a, unsigned b) { part_t *const p = add(TWO, 2); p->len[0] = (uint16_t)a; p->len[1] = (uint16_t)b; }

static void add_bits(const uint8_t *data, size_t n, unsigned used, unsigned zero, unsigned one)
{
    part_t *p;
    if (!n) return;
    if (!used || used > 8) used = 8;
    p = add(BITS, (uint32_t)(n * 8 - 8 + used));
    p->p = data;
    p->n[0] = p->n[1] = 2;
    p->len[0] = (uint16_t)zero;
    p->len[1] = (uint16_t)one;
}

static void add_saved(const uint8_t *data, size_t n)
{
    if (!n) return;
    add_tone(PILOT, data[0] & 0x80 ? 3223 : 8063);
    add_two(SYNC1, SYNC2);
    add_bits(data, n, 8, ZERO, ONE);
}

/* CSW's runs, inflated if they are packed; pulses: how many there are to be */
static void add_runs(const uint8_t *data, size_t n, bool packed, uint32_t pulses, uint32_t rate)
{
    part_t *p;
    if (!rate) return;
    if (packed) {
        const size_t room = (size_t)pulses * 5 + 16;
        long got;
        if (pulses > 4u << 20 || (got = inflate_zlib(NULL, room, data, n)) < 0 || !(tape.packed = disk_malloc((size_t)got + 1))) return;
        if (inflate_zlib(tape.packed, (size_t)got, data, n) != got) return;
        data = tape.packed;
        n = (size_t)got;
    }
    p = add(RUNS, 1);
    p->p = data;
    p->end = data + n;
    p->wide = rate;
    tape.rest = 0;
}

/* a table of symbols of #19: the flags and `per` lengths each. NULL: it does not fit */
static const uint8_t *add_symbols(const uint8_t *p, const uint8_t *end, uint32_t total, unsigned per, unsigned symbols, bool runs)
{
    const size_t table = symbols * (1 + 2 * (size_t)per);
    unsigned width = 0;
    size_t n;
    part_t *a;
    if (!total) return p;
    if (!symbols) symbols = 256;
    while (1u << width < symbols) width++;
    if ((size_t)(end - p) < table) return NULL;
    n = runs ? 3 * (size_t)total : ((size_t)total * width + 7) / 8;
    if ((size_t)(end - p) - table < n) return NULL;
    a = add(SYMBOLS, total);
    a->sym[0] = p;
    a->p = p + table;
    a->end = a->p + n;
    a->per = (uint8_t)per;
    a->width = (uint8_t)(runs ? 0 : width);
    a->n[0] = (uint8_t)(symbols - 1);
    a->n[1] = !runs;
    return a->end;
}

/* TZX: false if there is nothing to hear in it. next: where the tape goes on */
static void tzx(const uint8_t *b, size_t n, size_t *next)
{
    const uint8_t id = b[0], *const at = b + 1;
    switch (id) {
    case 0x10:
        add_saved(b + 5, n - 5);
        add_pause(le16(at));
        break;
    case 0x11:
        add_tone(le16(at), le16(at + 10));
        add_two(le16(at + 2), le16(at + 4));
        add_bits(b + 19, n - 19, at[12], le16(at + 6), le16(at + 8));
        add_pause(le16(at + 13));
        break;
    case 0x12: add_tone(le16(at), le16(at + 2)); break;
    case 0x13: if (at[0]) add(WORDS, at[0])->p = at + 1; break;
    case 0x14:
        add_bits(b + 11, n - 11, at[4], le16(at), le16(at + 2));
        add_pause(le16(at + 5));
        break;
    case 0x15:
        if (n > 9) {
            part_t *const p = add(SAMPLES, (uint32_t)((n - 9) * 8 - 8 + (at[4] && at[4] < 8 ? at[4] : 8)));
            p->len[0] = (uint16_t)le16(at);
            p->p = b + 9;
        }
        add_pause(le16(at + 2));
        break;
    case 0x18:
        if (n < 15) break;
        add_runs(b + 15, n - 15, at[9] == 2, le32(at + 10), le24(at + 6));
        add_pause(le16(at + 4));
        break;
    case 0x19:
        if (n >= 19) {
            const uint8_t *p = b + 19;
            p = add_symbols(p, b + n, le32(at + 6), at[10], at[11], true);
            if (p) add_symbols(p, b + n, le32(at + 12), at[16], at[17], false);
        }
        add_pause(le16(at + 4));
        break;
    case 0x20:
        if (le16(at)) add_pause(le16(at));
        else add(STOP, 1);
        break;
    case 0x2A: if (!zx.model || !zx.model->paged) add(STOP, 1); break;
    case 0x2B: if (n > 5) tape.next = at[4] & 1; break;
    case 0x23: {
        const int by = (int16_t)le16(at);
        size_t a = tape.playing_block;
        if (by >= 0) for (int i = 0; i < by; i++) {
            const size_t k = tapefile_next(F_TZX, tape.data, tape.size, a);
            if (!k) { a = tape.size; break; }
            a += k;
        } else {                                    /* so many before this one: count them from the start */
            int here = 0;
            size_t p = 10;
            while (p < a) { p += tapefile_next(F_TZX, tape.data, tape.size, p); here++; }
            for (p = 10; here + by > 0; here--) p += tapefile_next(F_TZX, tape.data, tape.size, p);
            a = p;
        }
        *next = by ? a : tape.size;                 /* to itself: for ever */
        break;
    }
    case 0x24: tape.loop = *next; tape.loops = le16(at); break;
    case 0x25: if (tape.loops > 1) { tape.loops--; *next = tape.loop; } break;
    case 0x26: case 0x27: {
        /* a call's blocks, one after the other: each comes back by #27 to the call */
        const uint8_t *c = b;
        int by;
        size_t p = 10, a;
        int here = 0;
        if (id == 0x26) { tape.back = tape.playing_block; tape.call = 0; }
        else if (!tape.back) break;
        c = tape.data + tape.back;
        *next = tape.back + 3 + 2 * le16(c + 1);
        if (tape.call >= le16(c + 1)) { tape.back = 0; break; }
        by = (int16_t)le16(c + 3 + 2 * tape.call++);
        while (p < tape.back) { p += tapefile_next(F_TZX, tape.data, tape.size, p); here++; }
        for (a = 10, here += by; here > 0; here--) {
            const size_t k = tapefile_next(F_TZX, tape.data, tape.size, a);
            if (!k) break;
            a += k;
        }
        *next = a;
        break;
    }
    default: break;
    }
}

static void pzx(const uint8_t *b, size_t n, size_t *next)
{
    const uint8_t *const d = b + 8, *const end = b + n;
    if (!memcmp(b, "PULS", 4)) {
        /* what the ROM saves, in the way a list of pulses has it: a tone and two pulses. Then its data are with it */
        const size_t words = (n - 8) / 2;
        part_t *p;
        if (words == 4 && le16(d) > 0x8000 && le16(d + 2) < 0x8000 && le16(d + 4) < 0x8000 && le16(d + 6) < 0x8000) {
            add_tone(le16(d + 2), le16(d) & 0x7FFF);
            tape.part[0].level = 0;
            add_two(le16(d + 4), le16(d + 6));
        } else {
            p = add(RLE, 1);
            p->p = d;
            p->end = d + words * 2;
            p->level = 0;
            return;
        }
        {
            const size_t k = tapefile_next(F_PZX, tape.data, tape.size, *next);
            if (!k || memcmp(tape.data + *next, "DATA", 4)) return;
            b = tape.data + *next;
            *next += k;
            pzx(b, k, next);
        }
    } else if (!memcmp(b, "DATA", 4) && n >= 16) {
        const uint32_t count = le32(d) & 0x7FFFFFFF;
        const unsigned zeros = d[6], ones = d[7];
        const uint8_t *const table = d + 8, *const data = table + 2 * (zeros + ones);
        part_t *p;
        if (data > end || ((uint64_t)count + 7) / 8 > (size_t)(end - data) || !zeros || !ones) return;
        if (count) {
            p = add(BITS, count);
            p->level = d[3] >> 7;
            p->p = data;
            p->n[0] = (uint8_t)zeros;
            p->n[1] = (uint8_t)ones;
            p->sym[0] = table;
            p->sym[1] = table + 2 * zeros;
            p->len[0] = (uint16_t)le16(p->sym[0]);
            p->len[1] = (uint16_t)le16(p->sym[1]);
        }
        if (le16(d + 4)) add_tone(le16(d + 4), 1);
    } else if (!memcmp(b, "PAUS", 4) && n >= 12) {
        part_t *const p = add(HOLD, 1);
        p->wide = le32(d) & 0x7FFFFFFF;
        p->level = d[3] >> 7;
    } else if (!memcmp(b, "STOP", 4) && n >= 10) {
        if (!le16(d) || !zx.model || !zx.model->paged) add(STOP, 1);
    }
}

/* the next block that has something to hear; false: the end */
static bool next_block(void)
{
    if (tape.packed) free(tape.packed);
    tape.packed = NULL;
    tape.parts = tape.now = 0;
    tape.done = tape.sub = 0;
    for (int hops = 0; !tape.parts && hops < 100000; hops++) {
        const size_t at = tape.block, n = tapefile_next(tape.format, tape.data, tape.size, at);
        const uint8_t *const b = tape.data + at;
        size_t next = at + n;
        if (!n) return false;
        tape.playing_block = at;
        switch (tape.format) {
        case F_TAP:
            add_saved(b + 2, n - 2);
            add_pause(1000);
            break;
        case F_TZX: tzx(b, n, &next); break;
        case F_PZX: pzx(b, n, &next); break;
        case F_CSW:
            if (b[0x17] == 1) {
                add_runs(b + 0x20, n - 0x20, false, 0, le16(b + 0x19));
                tape.next = b[0x1C] & 1;
            } else if (n >= 0x34 && 0x34u + b[0x23] <= n) {
                add_runs(b + 0x34 + b[0x23], n - 0x34 - b[0x23], b[0x21] == 2, le32(b + 0x1D), le32(b + 0x19));
                tape.next = b[0x22] & 1;
            }
            break;
        default: return false;
        }
        tape.block = next;
    }
    return tape.parts != 0;
}

/* ---- pulses --------------------------------------------------------------------------------- */

/* the length of the pulse that begins now, whose level is in tape.next; 0: none, the tape stops.
 * What it leaves in tape.next is the next one's. */
static uint32_t pulse(void)
{
    for (int empty = 0; empty < 100000; empty++) {
        part_t *const p = &tape.part[tape.now];
        uint32_t n = 0;
        bool over = false;

        if (tape.now >= tape.parts) {
            if (!next_block()) return 0;
            continue;
        }
        if (p->level < 2) { tape.next = p->level; p->level = 2; }
        switch (p->kind) {
        case TONE: n = p->len[0]; over = ++tape.done >= p->count; break;
        case TWO: n = p->len[tape.done]; over = ++tape.done == 2; break;
        case WORDS: n = le16(p->p + 2 * tape.done); over = ++tape.done >= p->count; break;
        case RLE:
            if (!tape.sub) {                        /* a count, if it is above #8000; then 15 or 31 bits */
                tape.sub = 1;
                if (p->end - p->p < 2) { over = true; tape.sub = 0; break; }
                n = le16(p->p);
                p->p += 2;
                if (n > 0x8000 && p->end - p->p >= 2) { tape.sub = n & 0x7FFF; n = le16(p->p); p->p += 2; }
                if (n >= 0x8000 && p->end - p->p >= 2) { n = (n & 0x7FFF) << 16 | le16(p->p); p->p += 2; }
                p->wide = n;
            }
            n = p->wide;
            tape.sub--;
            if (!n) { tape.next ^= 1; continue; }   /* a pulse of no length turns the level over */
            break;
        case BITS: {
            const int bit = p->p[tape.done >> 3] << (tape.done & 7) & 0x80 ? 1 : 0;
            n = p->sym[bit] ? le16(p->sym[bit] + 2 * tape.sub) : p->len[bit];
            if (++tape.sub >= p->n[bit]) { tape.sub = 0; over = ++tape.done >= p->count; }
            if (!n) {
                tape.next ^= 1;
                if (over) { tape.now++; tape.done = 0; }
                continue;
            }
            break;
        }
        case SAMPLES: {
            const uint32_t i = tape.done;
            const int level = p->p[i >> 3] << (i & 7) & 0x80 ? 1 : 0;
            while (tape.done < p->count && (p->p[tape.done >> 3] << (tape.done & 7) & 0x80 ? 1 : 0) == level && tape.done - i < 1000) tape.done++;
            n = (tape.done - i) * p->len[0];
            tape.next = (uint8_t)level;
            over = tape.done >= p->count;
            break;
        }
        case RUNS: {
            uint64_t t;
            uint32_t samples;
            if (p->p >= p->end) { over = true; break; }
            samples = *p->p++;
            if (!samples && p->end - p->p >= 4) { samples = le32(p->p); p->p += 4; }
            t = (uint64_t)samples * 3500000u + tape.rest;
            n = (uint32_t)(t / p->wide);
            tape.rest = (uint32_t)(t % p->wide);
            if (!n) n = 1;
            break;
        }
        case QUIET:                                 /* the last edge has to be one; then it is low */
            if (!tape.done++) { n = MS; if (p->len[0] == 1) over = true; }
            else { n = (p->len[0] - 1u) * MS; tape.next = 0; over = true; }
            if (over) {
                tape.level = tape.next;
                tape.now++;
                tape.done = 0;
                tape.next = 0;
                return n | 0x80000000u;             /* its level is set here, and so is the next one's */
            }
            break;
        case HOLD:
            tape.now++;
            if (!p->wide) continue;
            tape.level = tape.next;
            return p->wide | 0x80000000u;
        case SYMBOLS: {
            const uint8_t *entry;
            unsigned symbol = 0;
            if (p->n[1]) {
                const uint32_t at = tape.done * p->width;
                for (unsigned i = 0; i < p->width; i++) symbol = symbol << 1 | (p->p[(at + i) >> 3] >> (7 - ((at + i) & 7)) & 1);
            } else symbol = p->p[3 * tape.done];
            if (symbol > p->n[0]) symbol = p->n[0];
            entry = p->sym[0] + symbol * (1 + 2 * (size_t)p->per);
            if (tape.sub < p->per) n = le16(entry + 1 + 2 * tape.sub);
            if (!tape.sub) {
                const int f = entry[0] & 3;
                if (f == 1) tape.next ^= 1;         /* the level goes on: tape.next is the other one */
                else if (f > 1) tape.next = f & 1;
            }
            if (n) tape.sub++;
            if (!n || tape.sub >= p->per) {         /* that symbol is over; a run may have it again */
                tape.sub = 0;
                if (p->n[1]) over = ++tape.done >= p->count;
                else if (++p->wide >= le16(p->p + 3 * tape.done + 1)) { p->wide = 0; over = ++tape.done >= p->count; }
            }
            break;
        }
        default:                                    /* STOP: it goes on from here with the next key */
            tape.now++;
            tape.done = 0;
            tape.stopped = true;
            return 0;
        }
        if (over) { tape.now++; tape.done = tape.sub = 0; }
        if (n) return n;
    }
    return 0;
}

static void go_on(int64_t base)
{
    const uint8_t before = tape.level;
    const uint32_t n = pulse();
    if (!n) {                               /* the last pulse has an end, too, and somebody waits for it */
        if (tape.level != tape.next && !tape.over) {
            tape.level = tape.next;
            sound_ear((int)(tape.edge - base), tape.level);
            tape.edge += 1000 * MS;
            tape.over = true;
        } else tape_play(false);
        return;
    }
    tape.over = false;
    if (!(n & 0x80000000u)) {
        tape.level = tape.next;
        tape.next ^= 1;
    }
    if (tape.level != before) sound_ear((int)(tape.edge - base), tape.level);
    tape.edge += n & 0x7FFFFFFF;
}

static int ear(int t)
{
    const int64_t time = clock_at(t), base = (int64_t)zx.frames * zx.frame_t;
    tape.reads++;
    while (tape.playing && time >= tape.edge) go_on(base);
    return tape.level;
}

/* ---- the recorder's keys --------------------------------------------------------------------- */

void tape_play(bool on)
{
    if (on && !tape.data) return;
    tape.playing = on;
    tape.edge = clock_at(zx.t);
    tape.quiet = 0;
    if (on) tape.stopped = false;
    zx.ear = on ? ear : NULL;
}

bool tape_playing(void) { return tape.playing; }

static void go_to(size_t at)
{
    tape.block = at;
    tape.level = 0;
    tape.next = 0;
    tape.loops = 0;
    tape.back = 0;
    next_block();
    if (!tape.parts) tape.playing_block = tape.size;
}

void tape_rewind(void) { if (tape.data) go_to(tapefile_first(tape.format)); }

bool tape_insert(const uint8_t *data, size_t size)
{
    tape_eject();
    if (!(tape.format = tapefile_format(data, size))) return false;
    tape.data = data;
    tape.size = size;
    tape_rewind();
    if (tape.parts) return true;
    tape_eject();
    return false;
}

void tape_eject(void)
{
    tape_play(false);
    if (tape.packed) free(tape.packed);
    memset(&tape, 0, sizeof tape);
}

int tape_at(void) { return tape.data ? tapefile_walk(tape.data, tape.size, -1, tape.playing_block, NULL, NULL) - 1 : -1; }

void tape_seek(int block)
{
    size_t at = 0;
    const bool on = tape.playing;
    if (!tape.data || block < 0 || tapefile_walk(tape.data, tape.size, block, tape.size, NULL, &at) != block + 1) return;
    if (tape.format == F_PZX && at) {               /* its tone is in the block before */
        size_t p = 0, k = 0, before = 0;
        for (; p < at; p += k) { before = p; k = tapefile_next(F_PZX, tape.data, tape.size, p); }
        if (!memcmp(tape.data + before, "PULS", 4)) at = before;
    }
    go_to(at);
    tape_play(on);
}

/* ---- the ROM's own loading and saving ------------------------------------------------------------ */

/* the data that the ROM would load, if they are what plays: its tone, two pulses and its kind of bits */
static part_t *for_rom(void)
{
    const part_t *const p = &tape.part[tape.now];
    if (tape.now + 2 >= tape.parts || p->kind != TONE || p->count < 257 || !tapefile_near(p->len[0], PILOT) || p[1].kind != TWO || p[2].kind != BITS) return NULL;
    if (p[2].n[0] != 2 || p[2].n[1] != 2 || !tapefile_near(p[2].len[0], ZERO) || !tapefile_near(p[2].len[1], ONE)) return NULL;
    return &tape.part[tape.now + 2];
}

/* the 48K's ROM is at 0, and the CPU in its LD-BYTES, waiting for a tone; how deep in the stack SA/LD-RET is, or -1 */
static int waits(void)
{
    const uint8_t *const rom = zx.rd[0];
    const uint16_t pc = zx.cpu.pc.w;
    int up = 0;
    if (pc < 0x0562 || pc > 0x0604 || rom[0x0556] != 0x14 || rom[0x0557] != 0x08) return -1;
    while (up < 6 && (zx_peek((uint16_t)(zx.cpu.sp.w + up)) | zx_peek((uint16_t)(zx.cpu.sp.w + up + 1)) << 8) != 0x053F) up += 2;
    return up == 6 ? -1 : up;                       /* not called the usual way */
}

/* LD-BYTES (#0556) waits for the pilot: do what it would do with this block */
static bool rom_load(void)
{
    z80_t *const z = &zx.cpu;
    const part_t *const d = for_rom();
    const int up = d ? waits() : -1;
    const uint8_t *p, *end;
    uint8_t parity = 0;
    bool ok = false;

    if (up < 0 || !(z->af_alt.lo & 1)) return false;                /* VERIFY */
    p = d->p;
    end = p + d->count / 8;
    if (p < end && *p == z->af_alt.hi) {
        parity = *p++;
        while (z->de.w && p < end) {
            parity ^= *p;
            zx_poke(z->ix.w++, *p++);
            z->de.w--;
        }
        if (!z->de.w && p < end) ok = (parity ^= *p) == 0;
    }
    z->af.hi = z->hl.hi = parity;
    z->af.lo = ok ? 0x01 : 0x00;
    z->sp.w = (uint16_t)(z->sp.w + up + 2);
    z->pc.w = 0x053F;                                               /* SA/LD-RET */
    tape.edge = clock_at(zx.t);
    tape.done = tape.sub = 0;
    if (ok && p + 1 < end) {                                        /* there is more: a loader of the program's own takes it */
        tape.now += 2;
        tape.done = (uint32_t)(p + 1 - d->p) * 8;
        tape.next = d->level < 2 ? d->level : 1;
        tape.level = !tape.next;
        return true;
    }
    tape.now += 3;
    tape.level = tape.next = 0;
    if (tape.now < tape.parts && tape.part[tape.now].kind == QUIET) tape.edge += tape.part[tape.now++].len[0] * MS;
    if (tape.now >= tape.parts && !next_block()) tape_play(false);
    return true;
}

bool tape_fast_frame(void)
{
    const bool listened = tape.reads > 100;

    tape.reads = 0;
    if (tape.stopped && !tape.playing && waits() >= 0) tape_play(true);     /* it said "stop the tape": now it wants more */
    if (!tape.playing) return false;
    if (rom_load()) {
        tape.quiet = 0;
        return true;
    }
    if (listened) tape.quiet = 0;
    else if (tape.quiet < 25) tape.quiet++;
    else tape.edge += zx.frame_t;
    return tape.playing && tape.quiet < 25;
}

bool tape_save_frame(bool fast, bool (*put)(const uint8_t *data, size_t size))
{
    static bool saving;
    z80_t *const z = &zx.cpu;
    const uint8_t *const rom = zx.rd[0];
    const uint16_t pc = z->pc.w, from = (uint16_t)(z->ix.w + 1);
    /* from SA-FLAG on: DE has the flag byte in it, IX is one before the data, and A' is the flag */
    const bool there = pc >= 0x04D8 && pc <= 0x04E5 && rom[0x04C2] == 0x21 && rom[0x04C3] == 0x3F && rom[0x04C4] == 0x05;
    const unsigned n = (uint16_t)(z->de.w - 1);
    uint8_t part[64], parity = z->af_alt.hi;
    bool ok;

    if (!there) saving = false;
    if (!there || saving) return false;
    saving = true;
    part[0] = (uint8_t)(n + 2);
    part[1] = (uint8_t)((n + 2) >> 8);
    part[2] = parity;
    if (n + 2 > 0xFFFF) return false;
    ok = put(part, 3);
    for (unsigned i = 0, k = 0; ok && i <= n; i++) {
        part[k] = i < n ? zx_peek((uint16_t)(from + i)) : parity;
        parity ^= part[k++];
        if (k == sizeof part || i == n) { ok = put(part, k); k = 0; }
    }
    if (ok && fast) {
        z->ix.w = (uint16_t)(from + n);
        z->de.w = 0xFFFF;
        z->af.lo |= 1;
        z->pc.w = (uint16_t)(zx_peek(z->sp.w) | zx_peek((uint16_t)(z->sp.w + 1)) << 8);
        z->sp.w = (uint16_t)(z->sp.w + 2);
        saving = false;
    }
    return ok;
}
