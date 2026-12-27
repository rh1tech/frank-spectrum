/*
 * frank-spectrum: the board's side
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Core 0 runs the machine, a frame for each of the display's, and polls the
 * keyboards. Core 1 has the video interrupt and makes the sound in between.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico.h"
#include "frank/audio.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "frank/storage.h"
#include "frank/video.h"
#include "pico/stdlib.h"
#include <arm_acle.h>
#include "ahead.h"
#include "app.h"
#include "aytune.h"
#include "debug.h"
#include "disk.h"
#include "history.h"
#include "rzxrec.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "rzx.h"
#include "gs.h"
#include "tape.h"
#include "zx.h"

uint8_t buffers[2][ZX_FB] __attribute__((aligned(4)));
uint8_t *volatile shown = buffers[0];
static bool mixed[2];                       /* that buffer has two pictures: zx_mix() */
void video_unmix(uint8_t *fb) { bool *const m = &mixed[fb == buffers[1]]; if (*m) zx_unmix(fb); *m = false; }
bool shown_mixed(void) { return mixed[shown == buffers[1]]; }
static uint16_t palette[16], dim[16];      /* dim: every second line of a tube */
static uint32_t tube_y[16], tube_c[16];     /* a colour as 8 bits each of R, G, B: its Y; a quarter of what it is more than that, and 32 */
uint32_t video_colour(int i) { const uint32_t c = palette[i & 15]; return ((c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 15)) * 0x11; }
static uint32_t worst_us, last_us, late_frames;
static volatile uint8_t showing;            /* SHOW_* */
static volatile bool held, in_sound;
static int display_mode;

/* ---- core 1 ------------------------------------------------------------------ */

/* a line of 704, as colours: with a palette the driver's lookup of each does not fit into a line's 32 us */
static void __not_in_flash_func(widen)(uint32_t *to, const uint8_t *from, const uint32_t *hires)
{
    for (unsigned u = 0; u < ZX_STRIDE / 4; u++, from += 4, to += 8) {
        if (hires[u >> 5] >> (u & 31) & 1 && from[3] == 1) {     /* ULAplus: 8 pixels, their colours by the attribute */
            const uint16_t *const of = zx.plus_rgb + (from[2] >> 6) * 16;
            const uint32_t ink = of[from[2] & 7] * 0x10001u, paper = of[8 + (from[2] >> 3 & 7)] * 0x10001u;
            for (unsigned i = 0; i < 8; i++) to[i] = from[0] << i & 0x80 ? ink : paper;
        } else if (hires[u >> 5] >> (u & 31) & 1) {
            const uint16_t *const of = zx.plus_rgb + 16;        /* ULAplus: 24 to 31 of its 64 */
            const uint32_t ink = from[3] ? of[from[2] & 15] : palette[from[2] & 15], paper = from[3] ? of[from[2] >> 4] : palette[from[2] >> 4];
            const uint32_t pair[4] = { paper | paper << 16, paper | ink << 16, ink | paper << 16, ink | ink << 16 };
            const unsigned l = from[0], r = from[1];
            to[0] = pair[l >> 6];
            to[1] = pair[l >> 4 & 3];
            to[2] = pair[l >> 2 & 3];
            to[3] = pair[l & 3];
            to[4] = pair[r >> 6];
            to[5] = pair[r >> 4 & 3];
            to[6] = pair[r >> 2 & 3];
            to[7] = pair[r & 3];
        } else for (unsigned i = 0; i < 4; i++) {
            to[i * 2] = palette[from[i] >> 4] * 0x10001u;
            to[i * 2 + 1] = palette[from[i] & 15] * 0x10001u;
        }
    }
}

/* the same where a marked unit is of two pictures: half of each */
static void __not_in_flash_func(widen_mixed)(uint32_t *to, const uint8_t *from, const uint32_t *marks)
{
    for (unsigned u = 0; u < ZX_STRIDE / 4; u++, from += 4, to += 8) {
        if (marks[u >> 5] >> (u & 31) & 1) {
            const uint32_t a0 = palette[from[2] & 15], a1 = palette[from[2] >> 4], b0 = palette[from[3] & 15], b1 = palette[from[3] >> 4];
#define HALF(p, q) (((p) & (q)) + (((p) ^ (q)) >> 1 & 0x777)) * 0x10001u
            const uint32_t colour[4] = { HALF(a0, b0), HALF(a0, b1), HALF(a1, b0), HALF(a1, b1) };
#undef HALF
            const unsigned a = from[0], b = from[1];
            for (unsigned i = 0; i < 8; i++) to[i] = colour[(a >> (7 - i) & 1) << 1 | (b >> (7 - i) & 1)];
        } else for (unsigned i = 0; i < 4; i++) {
            to[i * 2] = palette[from[i] >> 4] * 0x10001u;
            to[i * 2 + 1] = palette[from[i] & 15] * 0x10001u;
        }
    }
}

/* PAL has the colour at a fifth of the picture's detail: Y as it is, the rest the mean of four pixels, a little late */
static void __not_in_flash_func(widen_pal)(uint32_t *to, const uint8_t *from)
{
    uint32_t a, b, c, d, sum;
    a = b = c = tube_c[from[0] >> 4];
    sum = a + b + c;
    for (unsigned i = 0; i < ZX_STRIDE; i++) {
        const unsigned two = from[i];
        uint32_t v;
#define DOT(p) do { d = tube_c[p]; sum += d; v = __uqsub8(__uhadd8(tube_y[p], sum), 0x404040); v = __uqsub8(__uqadd8(v, 0xC3C3C3), 0xC3C3C3); \
        *to++ = ((v >> 10 & 0xF00) | (v >> 6 & 0xF0) | (v >> 2 & 15)) * 0x10001u; sum -= a; a = b; b = c; c = d; } while (0)
        DOT(two >> 4);
        DOT(two & 15);
#undef DOT
    }
}

static void __not_in_flash_func(darken)(uint32_t *to, const uint32_t *from)
{
    for (unsigned i = 0; i < ZX_W; i++) to[i] = (from[i] >> 1 & 0x07770777) + (from[i] >> 3 & 0x01110111);
}

static uint32_t line_us;                    /* the longest that a line took */
static void line_fill(uint32_t row, uint32_t sub, frank_line_t *out);
static void __not_in_flash_func(line)(uint32_t row, uint32_t sub, frank_line_t *out)
{
    const uint32_t t = timer_hw->timerawl;
    line_fill(row, sub, out);
    if (timer_hw->timerawl - t > line_us) line_us = timer_hw->timerawl - t;
}

static void __not_in_flash_func(line_fill)(uint32_t row, uint32_t sub, frank_line_t *out)
{
    static const uint8_t *frame;
    static bool two;
    static uint32_t wide[2][ZX_W], dark[ZX_W], last;
    const int tube = cfg.tube;
    if (showing != SHOW_PICTURE) {
        out->px = showing == SHOW_MENUS && row < 480 ? lend_row((int)row) : NULL;
        out->pal = NULL;
        out->w = 640;
        out->fmt = FRANK_PX_PAL8;
        out->xscale = 1;
        last = 0xFFFF;
        return;
    }
    if (!sub) {             /* another frame begins with a row that is not below the last */
        if (row <= last) { frame = shown; two = mixed[frame == buffers[1]]; }
        last = row;
    }
    if (frame && row < ZX_H) {
        const uint32_t *const hires = (const uint32_t *)(const void *)(frame + ZX_PICTURE) + row * 2;
        if (hires[0] | hires[1] || tube == TUBE_PAL) {  /* some of it in 512 across: all of it as those */
            uint32_t *to = wide[row & 1];
            if (!sub) {
                if (hires[0] | hires[1]) (two ? widen_mixed : widen)(to, frame + row * ZX_STRIDE, hires);
                else widen_pal(to, frame + row * ZX_STRIDE);
            } else if (tube) {
                darken(dark, to);
                to = dark;
            }
            out->px = to;
            out->w = 2 * ZX_W;
            out->fmt = FRANK_PX_RGB444;
            out->xscale = 1;
            return;
        }
    }
    out->px = frame && row < ZX_H ? frame + row * ZX_STRIDE : NULL;
    out->pal = tube && sub ? dim : palette;
    out->w = ZX_W;
    out->fmt = FRANK_PX_PAL4;
    out->xscale = 2;
}

#if VIDEO_ROWS
/* ---- composite, and HDMI from the PIO: the middle 320 x 240 of the picture, a palette index a pixel ----
 * 0 to 15 the machine's colours, 16 to 79 ULAplus's, from 80 on the halves of two of the
 * 16: of a Gigascreen's two pictures, and of two pixels of a line of 512 */
enum { ROW_W = 320, ROW_H = 240, ROW_RING = 4, MIXES = 80 };
static uint8_t mix[16][16], lum[256], rows[ROW_RING][ROW_W] __attribute__((aligned(4)));
static uint16_t plus_was[64];
static volatile bool full;                  /* the menus are 640 x 480, not halved */

static void row_colours(void)
{
    static uint8_t rgb[256][3];
    int n = MIXES;
#define PUT(i, c) (rgb[i][0] = (uint8_t)(((c) >> 8 & 15) * 17), rgb[i][1] = (uint8_t)(((c) >> 4 & 15) * 17), rgb[i][2] = (uint8_t)(((c) & 15) * 17))
    memcpy(plus_was, zx.plus_rgb, sizeof plus_was);
    for (int i = 0; i < 16; i++) PUT(i, palette[i]);
    for (int i = 0; i < 64; i++) PUT(16 + i, plus_was[i]);
    for (int a = 0; a < 16; a++) {
        mix[a][a] = (uint8_t)a;
        for (int b = 0; b < a; b++, n++) {
            const unsigned p = palette[a], q = palette[b];
            PUT(n, (p & q) + ((p ^ q) >> 1 & 0x777));
            mix[a][b] = mix[b][a] = (uint8_t)n;
        }
    }
#undef PUT
    frank_video_set_palette(rgb[0], 3);
}

void video_menu_palette(const uint32_t *rgb)
{
    for (int i = 0; i < 256; i++) lum[i] = (uint8_t)(((rgb[i] >> 16 & 255) * 77 + (rgb[i] >> 8 & 255) * 150 + (rgb[i] & 255) * 29) >> 8);
}

static const uint8_t *__not_in_flash_func(row)(uint32_t y)
{
    static const uint8_t *frame;
    static bool two;
    uint8_t *const line = rows[y % ROW_RING], *to = line;
    if (showing == SHOW_MENUS && full) return y < 480 ? lend_row((int)y) : NULL;
    if (y >= ROW_H || showing == SHOW_BLACK) return NULL;
    if (showing == SHOW_MENUS) {        /* 640 x 480: the lightest of each four, so that thin letters stay */
        const uint8_t *a = lend_row((int)(2 * y)), *b = lend_row((int)(2 * y + 1));
        for (int x = 0; x < ROW_W; x++, a += 2, b += 2) {
            uint8_t p = a[0];
            if (lum[a[1]] > lum[p]) p = a[1];
            if (lum[b[0]] > lum[p]) p = b[0];
            if (lum[b[1]] > lum[p]) p = b[1];
            *to++ = p;
        }
        return line;
    }
    if (!y || !frame) { frame = shown; two = mixed[frame == buffers[1]]; }
    const unsigned at = y + (ZX_H - ROW_H) / 2, first = (ZX_W - ROW_W) / 2 / 8;
    const uint32_t *const marks = (const uint32_t *)(const void *)(frame + ZX_PICTURE) + at * 2;
    const uint8_t *from = frame + at * ZX_STRIDE + first * 4;
    for (unsigned u = first; u < first + ROW_W / 8; u++, from += 4, to += 8) {
        if (!(marks[u >> 5] >> (u & 31) & 1)) {
            for (unsigned i = 0; i < 4; i++) to[i * 2] = from[i] >> 4, to[i * 2 + 1] = from[i] & 15;
        } else if (two) {               /* half of each picture */
            const unsigned a = from[0], b = from[1];
            for (unsigned i = 0; i < 8; i++)
                to[i] = mix[a << i & 0x80 ? from[2] >> 4 : from[2] & 15][b << i & 0x80 ? from[3] >> 4 : from[3] & 15];
        } else if (from[3] == 1) {      /* ULAplus: 8 pixels, their colours by the attribute */
            const unsigned of = 16 + (from[2] >> 6) * 16, ink = of + (from[2] & 7), paper = of + 8 + (from[2] >> 3 & 7);
            for (unsigned i = 0; i < 8; i++) to[i] = (uint8_t)(from[0] << i & 0x80 ? ink : paper);
        } else {                        /* 16 pixels of 512 across: a pair each, of ULAplus's the ink if there is any */
            const unsigned ink = from[2] & 15, paper = from[2] >> 4, bits = (unsigned)from[0] << 8 | from[1];
            const uint8_t none = (uint8_t)(from[3] ? 32 + paper : paper), all = (uint8_t)(from[3] ? 32 + ink : ink);
            const uint8_t one = from[3] ? all : mix[ink][paper];
            for (unsigned i = 0; i < 8; i++) {
                const unsigned p = bits >> (14 - 2 * i) & 3;
                to[i] = !p ? none : p == 3 ? all : one;
            }
        }
    }
    return line;
}
#endif

static void __not_in_flash_func(make_sound)(void)
{
    static int16_t pcm[1100 * 2];
    static int have, done;

    in_sound = true;
    __dmb();
    if (held) { in_sound = false; return; }
    for (int i = 0; i < 4 && gs_run(); i++) { }     /* the General Sound's Z80 has what this core does not need */
    if (done < have) {
        done += (int)frank_audio_write((const uint32_t *)pcm + done, (unsigned)(have - done));
        in_sound = false;
        return;
    }
    done = 0;
    have = sound_render(pcm);
    if (cfg.volume != 16) for (int i = 0; i < have * 2; i++) pcm[i] = (int16_t)(pcm[i] * cfg.volume / 16);
    if (have) {         /* the DAC's clock is not the display's: 0.3 % either way holds the ring half full */
        const unsigned room = frank_audio_free();
        sound_rate = room > 1200 ? 44232 : room < 800 ? 43968 : 44100;
    }
    in_sound = false;
}

static void core1_main(void) { frank_video_run(make_sound); }

void sound_hold(bool on)
{
    held = on;
    __dmb();
    while (on && in_sound) tight_loop_contents();
}

/* ---- the picture ----------------------------------------------------------------- */

static void frames(int n) { for (uint32_t f = frank_video_frame_count(); frank_video_frame_count() - f < (uint32_t)n;) tight_loop_contents(); }

/* the machine's 704 x 576 or the menus' 640 x 480 in the middle of the mode there is, so that a display
 * has nothing to find anew when a menu opens */
static void window(int what)
{
    const frank_timing_t *const t = frank_video_cur_timing();
    frank_window_t w = { .yscale = what == SHOW_MENUS ? 1 : 2 };
    const int width = what == SHOW_MENUS ? 640 : 2 * ZX_W, height = what == SHOW_MENUS ? 480 : 2 * ZX_H;
    w.w = (int16_t)(width < t->h_active ? width : t->h_active);
    w.h = (int16_t)(height < t->v_active ? height : t->v_active);
    w.x = (int16_t)((t->h_active - w.w) / 2);
    w.y = (int16_t)((t->v_active - w.h) / 2);
    w.src_x = (int16_t)((width - w.w) / 2);
    w.src_y = (int16_t)((height - w.h) / 2 / w.yscale);
    frank_video_set_window(&w);
}

bool video_show(int what)
{
#if VIDEO_ROWS
    showing = SHOW_BLACK;
    frames(2);
#if VIDEO_PIO
    full = what == SHOW_MENUS && frank_video_set_mode(640, 480);
    if (!full) frank_video_set_mode(ROW_W, ROW_H);
    frames(2);                  /* it changes at a frame's start, and is done with the memory lent for it */
#endif
    if (what == SHOW_PICTURE) row_colours();
    showing = (uint8_t)what;
    return true;
#endif
    const frank_timing_t *const t = frank_video_cur_timing();
    if (what == SHOW_MENUS && (!t || t->h_active < 640 || t->v_active < 480 || !frank_video_formats())) return false;
    showing = SHOW_BLACK;
    frames(2);
    if (what == SHOW_BLACK) return true;
    window(what);
    frames(2);
    showing = (uint8_t)what;
    return true;
}

void video_display(int display)
{
    static const int modes[DISPLAYS] = { FRANK_MODE_720x576_50, FRANK_MODE_640x480_50, FRANK_MODE_640x480_60 };
#if VIDEO_ROWS
#if FRANK_VIDEO_OUT_CVBS || VIDEO_PIO
    display_mode = DISPLAY_480_60;          /* 60 Hz: the frames go by the clock */
#else
    display_mode = DISPLAY_576;             /* PAL: by its fields */
#endif
    return;
#endif
    if (!frank_video_select_mode(modes[display])) return;
    display_mode = display;
    window(SHOW_PICTURE);
}

void video_colours(int colours)
{
    for (int i = 0; i < 16; i++) {
        const unsigned v = i & 8 ? 15 : colours == COLOURS_BRIGHT ? 14 : 12;
        const unsigned grey = ((i & 2 ? 77 : 0) + (i & 4 ? 150 : 0) + (i & 1 ? 29 : 0)) * v / 256;
        palette[i] = (uint16_t)(colours == COLOURS_GREY ? grey * 0x111 : (i & 2 ? v << 8 : 0) | (i & 4 ? v << 4 : 0) | (i & 1 ? v : 0));
        {
            const int c[3] = { palette[i] >> 8, palette[i] >> 4 & 15, palette[i] & 15 }, y = (c[0] * 299 + c[1] * 587 + c[2] * 114) * 8 / 1000;
            dim[i] = (uint16_t)((palette[i] >> 1 & 0x777) + (palette[i] >> 3 & 0x111));
            tube_y[i] = (uint32_t)y * 0x10101u;
            tube_c[i] = 0;
            for (int k = 0; k < 3; k++) tube_c[i] = tube_c[i] << 8 | (uint32_t)((c[k] * 8 - y + 130) / 4);
        }
    }
#if VIDEO_ROWS
    if (showing != SHOW_MENUS) row_colours();
#endif
}

/* Gigascreen: two pictures in turn that an eye, and a slow tube, take for one with more colours. By itself: where the
 * screen has changed its bank in each of the last frames. Before the finished one, zx.fb, is shown. */
static void giga(void)
{
    static int flips, rest;
    static uint8_t bank;
    const int i = zx.fb == buffers[1];
    const bool flipped = (zx.p7ffd ^ bank) & 8;
    bank = zx.p7ffd;
    flips = flipped ? (flips < 8 ? flips + 1 : 8) : 0;
    if (flips >= 6) rest = 25;
    else if (rest) rest--;
    if (cfg.giga == GIGA_OFF || (cfg.giga == GIGA_AUTO && !rest) || aytune_active() || zx.plus_on || zx.model->paging == PAGING_TIMEX) {
        if (mixed[i]) memset(zx.fb + ZX_PICTURE, 0, ZX_FB - ZX_PICTURE);    /* its marks from last time */
        mixed[i] = false;
        return;
    }
    zx_mix(zx.fb, shown, mixed[!i]);
    mixed[i] = true;
}

/* the frame after this one in its place, if there is the time: us is what this one took */
static uint32_t ahead_n;
static void run_ahead(uint32_t us)
{
    static uint8_t *room;
    static int rest;
    const uint32_t start = time_us_32();
    if (!cfg.ahead || rzx_active() || rec_active() || aytune_active() || debug_wanted() || tape_playing() || !ahead_can()) return;
    if (rest) { rest--; return; }
    if (!room && !(room = frank_psram_malloc(AHEAD_ROOM))) { cfg.ahead = 0; return; }
    ahead_frame(room);
    ahead_n++;
    /* a picture that jumps between now and next is worse than a late one: then for some seconds not */
    if (us + time_us_32() - start > 18000) rest = 250;
}

/* ---- the console ------------------------------------------------------------------ */

static void cmd_fast(const char *a) { if (*a) cfg.fast_tape = *a == '1'; printf("fast tape: %s\n", cfg.fast_tape ? "on" : "off"); }

static void cmd_play(const char *a) { (void)a; if (away()) return; tape_play(!tape_playing()); printf("tape: %s\n", tape_playing() ? "plays" : "stopped"); }

static void cmd_aout(const char *a)
{
    const frank_audio_out_t out = !strcmp(a, "hdmi") ? FRANK_AUDIO_HDMI : !strcmp(a, "i2s") ? FRANK_AUDIO_I2S
                                : !strcmp(a, "pwm") ? FRANK_AUDIO_PWM : FRANK_AUDIO_AUTO;
    if (*a) frank_audio_switch(out, 44100);
    printf("sound: %s\n", frank_audio_name());
}

/* a note without a program, e.g. "7 62", "0 252", "8 15": A of 440 Hz on channel A */
static void cmd_ay(const char *a)
{
    int reg, value;
    if (away() || sscanf(a, "%d %d", &reg, &value) != 2) return;
    sound_ay_write(zx.t, 0xFFFD, (uint8_t)reg);
    sound_ay_write(zx.t, 0xBFFD, (uint8_t)value);
}

static void cmd_late(const char *a)
{
    if (*a) zx_set_late(cfg.late = *a == '1');
    printf("ULA: %s\n", zx.late ? "late" : "early");
}

static void cmd_issue(const char *a)
{
    if (*a) zx.issue2 = cfg.issue2 = *a == '2';
    printf("48K: issue %d\n", cfg.issue2 ? 2 : 3);
}

static void cmd_stat(const char *a)
{
    (void)a;
    printf("%s: frame %lu, %lu us, worst %lu us, %lu late, tape %s%s, sound events lost %lu, frames skipped %lu, audio %s rate %lu, a line %lu us\n", zx.model->id,
           (unsigned long)zx.frames, (unsigned long)last_us, (unsigned long)worst_us, (unsigned long)late_frames, tape_playing() ? "in" : "stopped", rzx_active() ? ", rzx" : "",
           (unsigned long)sound_lost, (unsigned long)sound_skipped, frank_audio_name(), (unsigned long)sound_rate, (unsigned long)line_us);
    if (zx.extras & EXTRA_GS) {
        char gs[160];
        gs_text(gs, sizeof gs);
        printf("General Sound: %s\n", gs);
    }
    if (cfg.ahead) printf("ahead: %lu frames, the last had %d pages to put back\n", (unsigned long)ahead_n, ahead_pages());
    worst_us = late_frames = line_us = ahead_n = 0;
}

/* where a display's rate is another than the machine's, or a menu was open, the frames go by the clock */
static void pace(void)
{
    static uint32_t display;
    static uint64_t next;
    const uint64_t now = time_us_64();
#if VIDEO_ROWS
    if (memcmp(plus_was, zx.plus_rgb, sizeof plus_was)) row_colours();
#endif
    if (display_mode == DISPLAY_480_60) {
        const uint32_t us = (uint32_t)((uint64_t)zx.frame_t * 1000000 / zx.model->cpu_hz);
        if (now > next + 100000) next = now;            /* it was away */
        else if (now > next) late_frames++;
        while (time_us_64() < next) tight_loop_contents();
        next += us;
        return;
    }
    if (frank_video_frame_count() != display) late_frames++;
    while (frank_video_frame_count() == display) tight_loop_contents();
    display = frank_video_frame_count();
}

int main(void)
{
    frank_init(FW_NAME, FW_VERSION);
    machine_commands();
    keys_commands();
    states_commands();
    debugger_commands();
    menus_commands();
    frank_console_add("fast", cmd_fast, "0|1: load tapes as fast as it goes, the ROM's blocks at once");
    frank_console_add("play", cmd_play, "start or stop the tape");
    frank_console_add("issue", cmd_issue, "2|3: a 48K's ULA, and what its EAR input hears of MIC");
    frank_console_add("aout", cmd_aout, "hdmi|i2s|pwm|auto: where the sound goes");
    frank_console_add("ay", cmd_ay, "REGISTER VALUE: a write to the AY");
    frank_console_add("late", cmd_late, "0|1: the ULA's timing");
    frank_console_add("stat", cmd_stat, "the time a frame takes, the worst one since the last stat");
    frank_video_init();         /* first: the PIO's HDMI has its DMA channels by number, and a USB host takes any */
    frank_input_init();
    wires_init();

    disk_malloc = frank_psram_malloc;
    frank_sd_mount();
    config_load();
    wifi_load();
    history_keep(cfg.go_back);
    video_colours(cfg.colours);
#if VIDEO_ROWS
#if !VIDEO_PIO
    frank_video_set_composite_pal(true);    /* where there is a choice: a Spectrum's 50 Hz */
#endif
    frank_video_set_row_callback(row);      /* (video_colours() has set the palette: a second one before the start waits for ever on the PIO) */
#else
    frank_video_set_line_callback(line);
#endif
    video_display(cfg.display);
    zx.fb = buffers[1];
    if (!start_model(cfg.model)) start_model(ZX_48);
    frank_launch_core1(core1_main);
    frank_audio_init((frank_audio_out_t)cfg.audio, 44100);
    sound_set(cfg.stereo, cfg.turbosound);
    online_init();

    frank_watchdog_start(8000);
    frank_boot_ok();
    if (!cfg.welcome || !menus_welcome()) {
        if (cfg.autostart[0]) open_file(cfg.autostart, true);
    }
    for (uint32_t n = 0;; n++) {
        uint32_t start;
        unsigned want;
        frank_crumb(1, n);
        frank_watchdog_feed();
        frank_console_poll(NULL, NULL);
        /* DEL at power-on: a display that shows nothing with HDMI's sound. It stays so. */
        if (cfg.audio == FRANK_AUDIO_HDMI && frank_video_dvi_forced()) { cfg.audio = FRANK_AUDIO_AUTO; config_save(); }
        want = keys_poll();
        if (want & (WANT_MENU | WANT_FILES)) {
            menus_run(want & WANT_FILES);
            continue;
        }
        if (want & WANT_SAVE) state_save(0);
        if (want & WANT_LOAD) state_load(0);
        if (want & WANT_BACK) back_step();
        if (want & WANT_PICTURE) picture_save();
        if (want & WANT_BUTTON) machine_button();
        if (want & WANT_DEBUGGER) debugger_run(true);
        start = time_us_32();
        wires_tick();
        if (rzx_active()) {
            const int state = rzx_frame();
            if (state != RZX_PLAYS) {
                printf("rzx: %s at frame %u of %u\n", state == RZX_END ? "done" : "LOST", rzx_at(), rzx_frames());
                overlay_say(state == RZX_END ? "The recording is over" : "The recording does not fit here");
                rzx_close();
            }
            history_hole();
        } else if (debug_wanted()) {
            video_unmix(zx.fb);
            if (!history_debug_frame()) { debugger_run(false); continue; }
        } else if (aytune_active()) {
            zx_frame();
            aytune_frame();
        } else {
            history_begin();
            zx_frame();
            history_end();
        }
        run_ahead(time_us_32() - start);
        last_us = time_us_32() - start;
        if (last_us > worst_us) worst_us = last_us;
        overlay_draw(zx.fb);
        giga();
        shown = zx.fb;
        zx.fb = buffers[shown == buffers[0]];
        disks_tick();
        extras_tick();
        record_tick();
        rec_tick();
        if (!aytune_active()) history_tick(machine_model);
        if (cfg.fast_tape && !rzx_active() && !rec_active() && tape_fast_frame()) { history_hole(); continue; }
        if (!keys_fast()) pace();
    }
}
