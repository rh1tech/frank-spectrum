/*
 * frank-spectrum: beeper, AY-3-8912, TurboSound with or without FM, SAA1099, and DACs
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A sample is the mean of the output over its 79.4 T-states, not its value at one
 * moment, so that a beeper engine's pulses keep their widths.
 */
#include <string.h>
#include "chips.h"
#include "gs.h"
#include "zx.h"

/* ---- The queue: one writer, one reader ------------------------------------------ */

enum { Q = 8192, FE = 32, EAR = 33, END = 34, CLEAR = 35, SAA_DATA = 36, SAA_ADDRESS = 37, FM_DAC = 38,
       DAC = 40, FM_DATA = 44, FM_ADDRESS = 46 };
static uint32_t queue[Q];               /* value << 24 | what << 17 | T-state */
static volatile uint32_t head, tail, ends;
uint32_t sound_lost, sound_skipped;
volatile uint32_t sound_rate = 44100;

static bool mute;
ZX_FAST static void put(int t, unsigned what, unsigned value)
{
    if (mute) return;
    const uint32_t h = head;
    /* the last places are kept for the frames' ends: without them there is no time */
    if (h - __atomic_load_n(&tail, __ATOMIC_ACQUIRE) >= (what == END ? Q : Q - 16)) { sound_lost++; return; }
    queue[h % Q] = value << 24 | what << 17 | (uint32_t)(t < 0 ? 0 : t);
    __atomic_store_n(&head, h + 1, __ATOMIC_RELEASE);
    if (what == END) __atomic_store_n(&ends, ends + 1, __ATOMIC_RELEASE);
}

uint8_t *sound_memory(size_t *size) { *size = sizeof queue; return (uint8_t *)queue; }

/* ---- The machine's side ------------------------------------------------------------ */

static uint8_t regs[2][16], selected, chip;
static uint8_t turbo = TS_ON, fm_selected[2];
static bool ready_poll;                 /* a TurboSound FM: a read gives the YM2203's status */
static volatile uint8_t panning = SOUND_ACB;

void sound_set(int stereo, int turbosound)
{
    panning = (uint8_t)stereo;
    turbo = (uint8_t)turbosound;
    if (!turbo) chip = 0;
    if (turbo != TS_FM) ready_poll = false;
}

/* The YM2203's two timers, as its status shows them: 72 and 1152 of its clocks a step, and its clock is twice the AY's,
 * the CPU's own on every machine with a TurboSound */
static struct { uint16_t a; uint8_t b, mode, flags; uint64_t end_a, end_b; } timer[2];
static uint64_t clock_at(int t) { return (uint64_t)zx.frames * zx.frame_t + (unsigned)(t < 0 ? 0 : t); }

static void timers_run(int n, uint64_t now)
{
    const uint64_t a = 72u * (1024u - timer[n].a), b = 1152u * (256u - timer[n].b);
    if (timer[n].mode & 1 && now >= timer[n].end_a) {
        if (timer[n].mode & 4) timer[n].flags |= 1;
        timer[n].end_a += (now - timer[n].end_a) / a * a + a;
    }
    if (timer[n].mode & 2 && now >= timer[n].end_b) {
        if (timer[n].mode & 8) timer[n].flags |= 2;
        timer[n].end_b += (now - timer[n].end_b) / b * b + b;
    }
}

static void fm_write(int t, uint8_t v)
{
    const int n = chip;
    const uint64_t now = clock_at(t);
    timers_run(n, now);
    switch (fm_selected[n]) {
    case 0x24: timer[n].a = (uint16_t)(v << 2 | (timer[n].a & 3)); break;
    case 0x25: timer[n].a = (uint16_t)((timer[n].a & 0x3FC) | (v & 3)); break;
    case 0x26: timer[n].b = v; break;
    case 0x27:
        if (v & ~timer[n].mode & 1) timer[n].end_a = now + 72u * (1024u - timer[n].a);
        if (v & ~timer[n].mode & 2) timer[n].end_b = now + 1152u * (256u - timer[n].b);
        timer[n].mode = v & 15;
        timer[n].flags &= (uint8_t)~(v >> 4 & 3);
        break;
    default: break;
    }
    put(t, FM_DATA + (unsigned)n, v);
}

void sound_dac(int t, int which, uint8_t value) { put(t, DAC + (unsigned)which, value); }
void sound_saa(int t, bool address, uint8_t value) { if (chips_saa()) put(t, address ? SAA_ADDRESS : SAA_DATA, value); }

void sound_reset(void)
{
    memset(regs, 0, sizeof regs);
    selected = chip = fm_selected[0] = fm_selected[1] = 0;
    ready_poll = false;
    memset(timer, 0, sizeof timer);
    put(0, CLEAR, 0);
}

ZX_FAST void sound_fe(int t, uint8_t value) { put(t, FE, value >> 3 & 3); }
ZX_FAST void sound_ear(int t, int level) { put(t, EAR, level != 0); }

ZX_FAST void sound_ay_write(int t, uint16_t port, uint8_t value)
{
    static const uint8_t mask[16] = { 0xFF, 15, 0xFF, 15, 0xFF, 15, 31, 0xFF, 31, 31, 31, 0xFF, 0xFF, 15, 0xFF, 0xFF };
    if (port & 0x4000) {
        if (turbo && value >= 0xFE) {
            if (ready_poll || turbo == TS_FM) put(t, FM_DAC, 0);
            chip = value == 0xFE;
            ready_poll = false;
        }
        else if (turbo == TS_FM && value >= 0xF8) {     /* 11111frc: FM on at 0, the status at 0, which chip */
            if (chips_fm()) {
                chip = !(value & 1);
                ready_poll = !(value & 2);
                put(t, FM_DAC, !(value & 4));
            }
        } else {
            selected = value;
            if (turbo == TS_FM) {
                fm_selected[chip] = value;
                if (value >= 0x20) put(t, FM_ADDRESS + chip, value);
            }
        }
        return;
    }
    if (turbo == TS_FM && fm_selected[chip] >= 0x20) { fm_write(t, value); return; }
    if (selected > 15) return;                  /* the chip's upper address bits */
    value &= mask[selected];
    regs[chip][selected] = value;
    if (selected < 14) put(t, chip * 16u + selected, value);
}

void sound_mute(bool on)
{
    if (mute && !on) {
        mute = false;
        put(0, CLEAR, 0);
        for (unsigned n = 0; n < 2; n++) for (unsigned i = 0; i < 14; i++) if (regs[n][i]) put(0, n * 16u + i, regs[n][i]);
        put(0, FE, zx.fe >> 3 & 3);
    }
    mute = on;
}

void sound_aside(bool on)
{
    static struct { uint8_t regs[2][16], selected, chip, fm[2]; bool poll; } k;
    static __typeof__(timer) times;
    if (on) {
        memcpy(k.regs, regs, sizeof regs);
        memcpy(k.fm, fm_selected, 2);
        memcpy(times, timer, sizeof timer);
        k.selected = selected; k.chip = chip; k.poll = ready_poll;
    } else {
        memcpy(regs, k.regs, sizeof regs);
        memcpy(fm_selected, k.fm, 2);
        memcpy(timer, times, sizeof timer);
        selected = k.selected; chip = k.chip; ready_poll = k.poll;
    }
    mute = on;
}

uint8_t sound_ay_reg(int which, int reg) { return regs[which][reg & 15]; }
int sound_ay_chip(void) { return chip; }
int sound_ay_selected(void) { return selected; }
ZX_FAST uint8_t sound_ay_read(int t)
{
    if (ready_poll) {                           /* never busy: what is written is there at once */
        timers_run(chip, clock_at(t));
        return timer[chip].flags;
    }
    if (selected > 15) return 0xFF;
    /* a port that is an input has nothing on its pins */
    if (selected >= 14 && !(regs[chip][7] >> (selected - 8) & 1)) return 0xFF;
    return regs[chip][selected];
}

ZX_FAST void sound_frame_end(void) { put((int)zx.frame_t, END, 0); }

/* ---- The other side ------------------------------------------------------------------- */

typedef struct {
    uint8_t  r[16];
    uint16_t count[3], noise_count, env_count;
    uint8_t  tone[3], prescale, env_step;
    bool     env_up, env_hold;
    uint8_t  env;
    uint32_t noise;
} ay_t;

static ay_t ay[2];
static int beeper, tape_in;
static uint8_t dacs[4];
static uint32_t since, rest;            /* T-states into the sample; Bresenham's */
static int32_t sum[2], level[2];
static int tick_in;                     /* T-states to the AYs' next step */

/* the AY's DAC as measured by Matthew Westcott, of 10000 for one channel */
static const uint16_t dac[16] = { 0, 137, 205, 291, 424, 618, 847, 1369, 1691, 2647, 3527, 4499, 5704, 6873, 8482, 10000 };

ZX_FAST static void env_start(ay_t *c)
{
    c->env_step = 0;
    c->env_count = 0;
    c->env_hold = false;
    c->env_up = c->r[13] & 4;
    c->env = c->env_up ? 0 : 15;
}

ZX_FAST static void env_next(ay_t *c)
{
    if (c->env_hold) return;
    if (++c->env_step < 16) {
        c->env = (uint8_t)(c->env_up ? c->env_step : 15 - c->env_step);
        return;
    }
    c->env_step = 0;
    if (!(c->r[13] & 8)) {                      /* once, then silence */
        c->env = 0;
        c->env_hold = true;
    } else if (c->r[13] & 1) {                  /* hold, at the other end if it alternates */
        c->env = (c->env_up ^ (c->r[13] >> 1 & 1)) ? 15 : 0;
        c->env_hold = true;
    } else {
        if (c->r[13] & 2) c->env_up = !c->env_up;
        c->env = c->env_up ? 0 : 15;
    }
}

/* 8 of the AY's clocks, 16 T-states */
ZX_FAST static void ay_step(ay_t *c)
{
    for (int i = 0; i < 3; i++) {
        const unsigned period = c->r[2 * i] | c->r[2 * i + 1] << 8;
        if (++c->count[i] >= period) {
            c->count[i] = 0;
            c->tone[i] ^= 1;
        }
    }
    if (c->prescale ^= 1) return;
    if (++c->noise_count >= c->r[6]) {
        c->noise_count = 0;
        c->noise = c->noise >> 1 | ((c->noise ^ c->noise >> 3) & 1) << 16;
    }
    if (++c->env_count >= (c->r[11] | c->r[12] << 8)) {
        c->env_count = 0;
        env_next(c);
    }
}

ZX_FAST static void mix(void)
{
    static const uint8_t place[3][3] = { { 1, 1, 1 }, { 0, 1, 2 }, { 0, 2, 1 } };
    /* the ULA's output for MIC and EAR: 3.3 V high, MIC alone little more than 1/10 */
    static const int16_t out[4] = { 0, 900, 8800, 9600 };
    int32_t side[3] = { 0, 0, 0 };

    for (int n = 0; n < 2; n++) for (int i = 0; i < 3; i++) {
        const ay_t *const c = &ay[n];
        const unsigned off = c->r[7] >> i;
        const unsigned v = c->r[8 + i];
        if ((c->tone[i] | (off & 1)) & ((c->noise & 1) | (off >> 3 & 1)))
            side[place[panning][i]] += dac[v & 16 ? c->env : v & 15];
    }
    side[1] = side[1] * 7 / 10 + out[beeper] + tape_in * 1200;
    level[0] = side[0] + side[1] + (dacs[0] + dacs[1]) * 40;
    level[1] = side[2] + side[1] + (dacs[2] + dacs[3]) * 40;
}

static bool chips_on;

static void clear(void)
{
    memset(ay, 0, sizeof ay);
    for (int i = 0; i < 2; i++) {
        ay[i].noise = 1;
        ay[i].r[7] = 0xFF;
        env_start(&ay[i]);
    }
    beeper = tape_in = 0;
    memset(dacs, 0, sizeof dacs);
    chips_reset();
    tick_in = 16;
    chips_on = false;
}

/* the DC of a level that stands still goes away, as behind a capacitor */
ZX_FAST static int16_t ac(int32_t v, int32_t *dc)
{
    v = v * 5 / 10;
    *dc += (v * 1024 - *dc) >> 10;
    v -= *dc >> 10;
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

ZX_FAST int sound_render(int16_t *out)
{
    static int32_t dc[2];
    static uint32_t done;
    const uint32_t hz = zx.model->cpu_hz, rate = sound_rate;
    int now = 0, n = 0, added = 0;              /* so many samples have the borrowed chips in them */
    uint32_t behind = __atomic_load_n(&ends, __ATOMIC_ACQUIRE) - done;

    if (!behind) return 0;
    if (behind < 4) behind = 1;                 /* else: the machine ran ahead; be there at once */
    sound_skipped += behind - 1;
    mix();
    for (;;) {
        const uint32_t e = queue[tail % Q], what = e >> 17 & 0x7F;
        const uint8_t value = (uint8_t)(e >> 24);
        const int until = (int)(e & 0x1FFFF);

        while (behind == 1 && now < until) {
            uint32_t length = (hz + rest) / rate;      /* of this sample */
            int step = until - now;
            if (step > (int)(length - since)) step = (int)(length - since);
            if (chips_on && step > tick_in) step = tick_in;
            sum[0] += level[0] * step;
            sum[1] += level[1] * step;
            now += step;
            since += (uint32_t)step;
            if (since == length) {
                if (n < 1100) {
                    out[2 * n] = ac(sum[0] / (int32_t)length, &dc[0]);
                    out[2 * n++ + 1] = ac(sum[1] / (int32_t)length, &dc[1]);
                }
                rest = (hz + rest) % rate;
                since = 0;
                sum[0] = sum[1] = 0;
            }
            if (chips_on && !(tick_in -= step)) {
                tick_in = 16;
                ay_step(&ay[0]);
                ay_step(&ay[1]);
                mix();
            }
        }
        __atomic_store_n(&tail, tail + 1, __ATOMIC_RELEASE);
        if (what < 32) {
            ay_t *const c = &ay[what >> 4];
            c->r[what & 15] = value;
            if ((what & 15) == 13) env_start(c);
            chips_on = true;
        } else if (what == FE) beeper = value;
        else if (what == EAR) tape_in = value;
        else if (what >= DAC && what < DAC + 4) dacs[what - DAC] = value;
        else if (what >= SAA_DATA && what != END) {
            if (n > added) { chips_add(out + 2 * added, n - added); added = n; }
            if (what <= SAA_ADDRESS) chips_saa_write(what == SAA_ADDRESS, value);
            else if (what == FM_DAC) chips_fm_on(value);
            else chips_fm_write(what & 1, what >= FM_ADDRESS, value);
        }
        else if (what == CLEAR) clear();
        else if (what == END) {
            done++;
            if (behind == 1) {
                if (chips_any()) chips_add(out + 2 * added, n - added);
                gs_add(out, n, rate);
                return n;
            }
            behind--;
            now = 0;
        }
        mix();
    }
}
