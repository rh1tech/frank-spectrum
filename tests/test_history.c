/*
 * frank-spectrum: the last minute, backwards: every way to a moment gives the same machine; and a recording of a game,
 * played again, ends in it too, even after F7
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "debug.h"
#include "history.h"
#include "rzx.h"
#include "rzxrec.h"
#include "snapshot.h"
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4)));
static int bad;
static FILE *out;
static bool f_put(const void *p, size_t n) { return fwrite(p, 1, n, out) == n; }
static bool f_seek(uint32_t at) { return !fseek(out, (long)at, SEEK_SET); }
static bool f_cut(void) { return !fflush(out) && !ftruncate(fileno(out), ftell(out)); }
static bool f_sync(void) { return !fflush(out); }
static const rec_file_t file = { f_put, f_seek, f_cut, f_sync };

static uint8_t *load(const char *name, size_t *size)
{
    FILE *f = fopen(name, "rb");
    uint8_t *p;
    if (!f) { printf("FAIL: no %s\n", name); exit(1); }
    fseek(f, 0, SEEK_END); *size = (size_t)ftell(f); rewind(f);
    p = malloc(*size + 1);
    if (fread(p, 1, *size, f) != *size) exit(1);
    fclose(f);
    return p;
}

/* all that the program can see */
static uint32_t sum(void)
{
    const uint16_t c[] = { zx.cpu.pc.w, zx.cpu.sp.w, zx.cpu.af.w, zx.cpu.bc.w, zx.cpu.de.w, zx.cpu.hl.w, zx.cpu.ix.w, zx.cpu.iy.w, zx.cpu.af_alt.w,
        zx.cpu.bc_alt.w, zx.cpu.de_alt.w, zx.cpu.hl_alt.w, zx.cpu.wz.w, (uint16_t)(zx.cpu.i << 8 | zx.cpu.r), (uint16_t)(zx.cpu.im << 8 | (zx.cpu.state & 3)),
        (uint16_t)zx.t, zx.p7ffd, zx.fe };
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < sizeof c / 2; i++) h = (h ^ c[i]) * 16777619u;
    for (unsigned i = 0; i < sizeof zx_ram; i++) h = (h ^ ((const uint8_t *)zx_ram)[i]) * 16777619u;
    return h;
}

static void check(bool ok, const char *what) { if (!ok) { bad++; printf("wrong: %s\n", what); } }

/* somebody types, at random: BASIC, with sounds and errors */
static void frame(int model)
{
    static int left;
    if (!left--) {
        memset(zx.keys, 0x1F, sizeof zx.keys);
        if (rand() % 3) zx.keys[rand() & 7] &= (uint8_t)~(1 << rand() % 5);
        if (rand() % 4 == 0) zx.keys[7] &= (uint8_t)~2;
        left = 3 + rand() % 6;
    }
    history_begin();
    zx_frame();
    history_end();
    history_tick(model);
}

static void one(int model, const uint8_t *rom, const char *name)
{
    uint32_t sums[40], end, at_frame[2];
    const int was = bad;
    zx.fb = fb;
    zx_init(model, rom);
    debug_drop();
    history_forget();
    check(history_keep(true), "no memory");
    for (int i = 0; i < 730; i++) frame(model);

    /* half a frame with the debugger, and all of it back again */
    history_begin();
    zx_part_begin();
    debug_at(true);
    at_frame[0] = sum();
    for (int i = 0; i < 39; i++) { sums[i] = sum(); zx_part_one(); }
    end = sum();
    for (int i = 38; i >= 0; i--) { check(history_step(), "no step"); check(sum() == sums[i], "a step"); if (bad > was + 3) return; }
    check(sum() == at_frame[0] && !debug_part(), "the frame's start");
    /* over the edge into the frame before; forwards again it is the same one */
    check(history_step() && debug_part(), "no step over the edge");
    check(sum() != at_frame[0], "nothing happened");
    zx_part_one();
    check(zx_part_done(), "that was not its last");
    zx_part_end();
    history_end();
    debug_at(false);
    check(sum() == at_frame[0], "the edge");
    history_begin();
    memset(zx.keys, 0x1F, sizeof zx.keys);

    /* who wrote it: a cell only we have written to, 200 frames ago */
    zx_part_begin();
    debug_at(true);
    for (int i = 0; i < 39; i++) zx_part_one();
    if (rand() % 1 == 0) (void)end;
    {
        const uint16_t frames_cell = 0x5C78;    /* FRAMES: the interrupt counts there */
        const uint8_t v = zx_peek(frames_cell);
        check(history_find(&frames_cell, 1, false, NULL), "nobody has written it");
        zx.spy[0] = frames_cell; zx.spies = 1; zx.spy_fetch = false; zx_map(); zx.spied = false;
        zx_part_one();
        check(zx.spied, "that does not write there");
        check(zx_peek(frames_cell) == v, "it wrote something else");
        zx.spies = 0; zx_map();
    }
    {
        const uint16_t start[2] = { 0x0038, 0x1234 };
        check(history_find(start, 2, true, NULL) && zx.cpu.pc.w == 0x0038, "the last interrupt");
        check(history_find(start, 2, true, NULL) && zx.cpu.pc.w == 0x0038, "the one before it");
    }
    {
        const uint16_t never = 0x0066;
        const uint32_t s = sum();
        check(!history_find(&never, 1, true, NULL), "it was never there");
        check(sum() == s, "the search has moved it");
    }
    {
        static uint8_t trace[80000];
        const uint32_t s = sum();
        int held = 0;
        check(history_trace(trace) && sum() == s, "the trace has moved it");
        for (unsigned i = 0; i < zx.frame_t; i++) held += trace[i] == TRACE_HELD;
        (void)held;
    }
    while (!zx_part_done()) zx_part_one();
    zx_part_end();
    history_end();
    debug_drop();

    /* a recording, with F7 in it */
    out = fopen("build-host-tests/out.rzx", "w+b");
    for (int i = 0; i < 30; i++) frame(model);
    check(rec_start(model, &file), "it does not record");
    for (int i = 0; i < 333; i++) frame(model);
    check(history_undo() && rec_active(), "F7");
    for (int i = 0; i < 77; i++) frame(model);
    check(history_undo() && rec_active(), "F7 again");
    for (int i = 0; i < 158; i++) frame(model);
    end = sum();
    {
        const unsigned frames = rec_frames();
        size_t size, n;
        const uint8_t *snap;
        char inside[64];
        int state = RZX_LOST;
        check(rec_stop() && !fclose(out), "it could not be written");
        /* by our own rule of when INT is seen, and by the one for players that nothing is known of */
        for (int others = 0; others < 2; others++) {
        uint8_t *const p = load("build-host-tests/out.rzx", &size);    /* rzx_close() frees it */
        if (others) memcpy(p + 15, "something-else", 14);
        state = RZX_LOST;
        zx_init(model, rom);
        history_keep(false);
        if (rzx_open(p, size) && rzx_snapshot(inside, &snap, &n) == RZX_INSIDE && snapshot_model(inside, snap, n) == model
            && snapshot_load(inside, snap, n) && rzx_start()) while ((state = rzx_frame()) == RZX_PLAYS) { }
        check(state == RZX_END && rzx_at() == frames, "it cannot be played");
        check(sum() == end, "it ends elsewhere");
        rzx_close();
        }
        printf("%s: %u frames recorded, %zu KB, %d wrong\n", name, frames, size / 1024, bad - was);
    }
}

int main(void)
{
    static const struct { int model; const char *rom; } them[] = { { ZX_48, "roms/48.rom" }, { ZX_128, "roms/128.rom" }, { ZX_PLUS3, "roms/plus3.rom" },
        { ZX_PENTAGON, "testdata/roms/pentagon.rom" } };
    size_t size;
    srand(5);
    for (unsigned i = 0; i < sizeof them / sizeof them[0]; i++) one(them[i].model, load(them[i].rom, &size), zx_models[them[i].model].id);
    printf("%s: %d wrong\n", bad ? "FAIL" : "PASS", bad);
    return bad != 0;
}
