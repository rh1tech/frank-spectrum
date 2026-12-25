/*
 * frank-spectrum: the same block on every kind of tape has to give the same edges
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "inflate.h"
#include "tape.h"
#include "tapefile.h"
#include "zx.h"

enum { MAX = 60000 };
static uint8_t file[4000000], fb[ZX_FB] __attribute__((aligned(4))), rom[16384];
static const uint8_t data[] = { 0xFF, 0x00, 0xA5, 0x3C, 0x81, 0x5A };
static size_t n;
static int failed, total;
typedef struct { int n; uint32_t at[MAX]; } edges_t;
static edges_t known, got;

static void check(bool ok, const char *what) { total++; if (!ok) { failed++; printf("wrong: %s\n", what); } }
static void b1(unsigned v) { file[n++] = (uint8_t)v; }
static void b2(unsigned v) { b1(v); b1(v >> 8); }
static void b4(uint32_t v) { b2(v); b2(v >> 16); }
static void bytes(const void *p, size_t k) { memcpy(file + n, p, k); n += k; }

/* what EAR says at every T-state */
static bool listen(edges_t *e)
{
    int level = 0, quiet = 0;
    e->n = 0;
    zx.frames = 0; zx.t = 0;
    if (!tape_insert(file, n)) return false;
    tape_play(true);
    for (uint32_t t = 0; zx.ear && quiet < 12000000; t++, quiet++) {
        int now;
        zx.frames = t / zx.frame_t;
        now = zx.ear((int)(t % zx.frame_t));
        if (now != level) { if (e->n < MAX) e->at[e->n++] = t; level = now; quiet = 0; }
    }
    return true;
}

/* the lengths between the edges, from the sync on: a tone that begins low has its first edge a pulse later,
 * and then the pause's first ms, high, is one more at the end */
static bool same(const edges_t *a, const edges_t *b, int slack)
{
    int i = 1, j = 1, k = 0;
    while (i < a->n && a->at[i] - a->at[i - 1] > 1500) i++;
    while (j < b->n && b->at[j] - b->at[j - 1] > 1500) j++;
    if (abs(i - j) > 1 || abs(abs(a->n - i) - abs(b->n - j)) > 1) { printf("  %d and %d in the tone, %d and %d in all\n", i, j, a->n, b->n); return false; }
    for (; i < a->n && j < b->n; i++, j++, k++) {
        const int d = (int)(a->at[i] - a->at[i - 1]), e = (int)(b->at[j] - b->at[j - 1]);
        if (abs(d - e) > slack) { printf("  edge %d after the tone: %d, not %d\n", k, e, d); return false; }
    }
    return k >= (int)sizeof data * 16;
}

static void tzx(void) { n = 0; bytes("ZXTape!\x1A\1\24", 10); }
static void block(const char *tag, size_t *at) { bytes(tag, 4); *at = n; b4(0); }
static void done(size_t at) { const size_t k = n - at - 4; for (int i = 0; i < 4; i++) file[at + i] = (uint8_t)(k >> 8 * i); }

/* the block's pulses, as somebody would have recorded them */
static uint32_t pulse[MAX];
static int pulses(void)
{
    int k = 0;
    for (int i = 0; i < 3223; i++) pulse[k++] = PILOT;
    pulse[k++] = SYNC1; pulse[k++] = SYNC2;
    for (unsigned i = 0; i < sizeof data * 8; i++) for (int j = 0; j < 2; j++) pulse[k++] = data[i / 8] << (i & 7) & 0x80 ? ONE : ZERO;
    pulse[k++] = 3500;
    return k;
}

int main(void)
{
    size_t at;
    int k;
    zx.fb = fb;
    zx_init(ZX_48, rom);

    n = 0; b2(sizeof data); bytes(data, sizeof data);
    check(listen(&known) && known.n > 3300, "TAP");
    tzx(); b1(0x10); b2(1000); b2(sizeof data); bytes(data, sizeof data);
    check(listen(&got) && same(&known, &got, 0), "TZX #10");
    tzx(); b1(0x11); b2(PILOT); b2(SYNC1); b2(SYNC2); b2(ZERO); b2(ONE); b2(3223); b1(8); b2(1000); b2(sizeof data); b1(0); bytes(data, sizeof data);
    check(listen(&got) && same(&known, &got, 0), "TZX #11");
    tzx(); b1(0x12); b2(PILOT); b2(3223); b1(0x13); b1(2); b2(SYNC1); b2(SYNC2);
    b1(0x14); b2(ZERO); b2(ONE); b1(8); b2(1000); b2(sizeof data); b1(0); bytes(data, sizeof data);
    check(listen(&got) && same(&known, &got, 0), "TZX #12 #13 #14");
    tzx(); b1(0x24); b2(3223); b1(0x13); b1(1); b2(PILOT); b1(0x25); b1(0x13); b1(2); b2(SYNC1); b2(SYNC2);
    b1(0x14); b2(ZERO); b2(ONE); b1(8); b2(1000); b2(sizeof data); b1(0); bytes(data, sizeof data);
    check(listen(&got) && same(&known, &got, 0), "TZX, the tone a loop");
    /* a call of two blocks behind it that come back, and a jump over them */
    tzx(); b1(0x26); b2(2); b2(2); b2(4); b1(0x23); b2(5); b1(0x12); b2(PILOT); b2(3223); b1(0x27); b1(0x13); b1(2); b2(SYNC1); b2(SYNC2); b1(0x27);
    b1(0x14); b2(ZERO); b2(ONE); b1(8); b2(1000); b2(sizeof data); b1(0); bytes(data, sizeof data);
    check(listen(&got) && same(&known, &got, 0), "TZX, a call and a jump");
    /* generalised: symbol 0 is the tone's, 1 the two syncs; then a bit is one of two */
    tzx(); b1(0x19); at = n; b4(0); b2(1000); b4(2); b1(2); b1(2); b4(sizeof data * 8); b1(2); b1(2);
    b1(0); b2(PILOT); b2(0); b1(0); b2(SYNC1); b2(SYNC2); b1(0); b2(3223); b1(1); b2(1);
    b1(0); b2(ZERO); b2(ZERO); b1(0); b2(ONE); b2(ONE); bytes(data, sizeof data);
    done(at);
    check(listen(&got) && same(&known, &got, 0), "TZX #19");
    k = pulses();
    {                                       /* a direct recording: 79 T-states a sample, so an edge may be off by that */
        uint32_t t = 0, i = 0, end = 0, bit = 0;
        int level = 0, v = 0;
        size_t len;
        k--;                                /* the pause has the last one */
        tzx(); b1(0x15); b2(79); b2(1000); b1(8); len = n; b2(0); b1(0);
        for (end = pulse[0]; i < (uint32_t)k; t += 79) {
            while (i < (uint32_t)k && t >= end) { level ^= 1; if (++i < (uint32_t)k) end += pulse[i]; }
            if (i == (uint32_t)k) break;
            v = v << 1 | level;
            if (!(++bit & 7)) { b1((unsigned)v); v = 0; }
        }
        if (bit & 7) { b1((unsigned)v << (8 - (bit & 7))); file[len - 1] = bit & 7; }
        k = (int)(n - len - 3);
        file[len] = (uint8_t)k; file[len + 1] = (uint8_t)(k >> 8); file[len + 2] = (uint8_t)(k >> 16);
        check(listen(&got) && same(&known, &got, 80), "TZX #15");
    }
    for (int packed = 0; packed < 2; packed++) {            /* CSW: at 44100 Hz a sample is 79.4 T-states */
        static uint8_t runs[MAX * 5], z[MAX * 5 + 100];
        size_t m = 0;
        double t = 0;
        long was = 0;
        k = pulses();
        for (int i = 0; i < k; i++) {
            long now;
            t += pulse[i] * 44100.0 / 3500000;
            now = (long)(t + 0.5);
            if (now - was < 256) runs[m++] = (uint8_t)(now - was);
            was = now;
        }
        if (packed) {
            z[0] = 0x78; z[1] = 1;
            m = 2 + deflate_stored(z + 2, runs, m);
            memcpy(runs, z, m); m += 4;
        }
        n = 0; bytes("Compressed Square Wave\x1A\2\0", 25); b4(44100); b4((uint32_t)k); b1(packed ? 2 : 1); b1(0); b1(0); n = 0x34; bytes(runs, m);
        check(listen(&got) && same(&known, &got, 90), packed ? "CSW 2, packed" : "CSW 2");
        tzx(); b1(0x18); b4((uint32_t)(10 + m)); b2(1000); b2(44100); b1(0); b1(packed ? 2 : 1); b4((uint32_t)k); bytes(runs, m);
        check(listen(&got) && same(&known, &got, 90), packed ? "TZX #18, packed" : "TZX #18");
    }
    n = 0; block("PZXT", &at); b2(1); done(at);
    block("PULS", &at); b2(0x8000 | 3223); b2(PILOT); b2(SYNC1); b2(SYNC2); done(at);
    block("DATA", &at); b4(0x80000000u | sizeof data * 8); b2(945); b1(2); b1(2); b2(ZERO); b2(ZERO); b2(ONE); b2(ONE); bytes(data, sizeof data); done(at);
    block("PAUS", &at); b4(3500000); done(at);
    check(listen(&got) && got.n > 3300, "PZX plays");
    {                                       /* its last pulse is 945, not the pause's ms */
        const int d = (int)(got.at[got.n - 1] - got.at[got.n - 2]);
        check(d == 945, "PZX, the tail");
        got.n--;
        check(same(&known, &got, 0), "PZX");
    }
    n = 0; block("PZXT", &at); b2(1); done(at);
    block("PULS", &at); b2(0); b2(0x8001); b2(0x8001); b2(5); b2(1000); done(at);      /* low for none, high 65541, low 1000 */
    listen(&got);
    check(got.n == 3 && got.at[0] == 0 && got.at[1] == 65541 && got.at[2] == 66541, "PZX, a pulse of no length and a long one");

    /* cut and changed files: the sanitizer watches */
    {
        uint32_t r = 7;
        size_t whole;
        tzx();
        b1(0x24); b2(2); b1(0x26); b2(1); b2(1); b1(0x19); at = n; b4(0); b2(5); b4(2); b1(2); b1(2); b4(48); b1(2); b1(2);
        b1(0); b2(PILOT); b2(0); b1(0); b2(SYNC1); b2(SYNC2); b1(0); b2(9); b1(1); b2(1);
        b1(0); b2(ZERO); b2(ZERO); b1(0); b2(ONE); b2(ONE); bytes(data, 6); done(at);
        b1(0x25); b1(0x23); b2(1); b1(0x18); b4(14); b2(1); b2(44100); b1(0); b1(2); b4(3); b4(0x01020304); b1(0x15); b2(79); b2(1); b1(3); b2(2); b1(0); b2(0xA5);
        b1(0x21); b1(3); bytes("abc", 3); b1(0x33); b1(1); b1(0); b2(0); b1(0x20); b2(3);
        whole = n;
        for (int i = 0; i < 4000; i++) {
            uint8_t *p;
            size_t m = i < (int)whole ? (size_t)i : whole;
            if (!m) continue;
            p = malloc(m);
            memcpy(p, file, m);
            if (i >= (int)whole) for (int j = 0; j < 4; j++) { r = r * 1103515245 + 12345; p[10 + (r >> 8) % (m - 10)] = (uint8_t)(r >> 24); }
            for (int j = 0, c = tape_blocks(p, m); j < c; j++) { tape_block_t b; tape_block(p, m, j, &b); }
            if (tape_insert(p, m)) {
                tape_seek(1);
                tape_play(true);
                for (int j = 0; j < 400 && zx.ear; j++) { zx.frames += 1; zx.ear((int)(r % 60000)); }
                tape_at();
                tape_eject();
            }
            free(p);
        }
        check(true, "broken files");
    }
    printf("%s: tapes, %d checks, %d wrong\n", failed ? "FAIL" : "PASS", total, failed);
    return failed != 0;
}
