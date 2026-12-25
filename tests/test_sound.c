/*
 * frank-spectrum: pitch, length and level of what the chips play
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[32768];
static int16_t pcm[2 * 44100 * 2];
static int failed;

static void expect(const char *what, double got, double want, double tolerance)
{
    const int bad = fabs(got - want) > tolerance;
    failed += bad;
    printf("%s %s: %.2f, %.2f expected\n", bad ? "FAIL" : "ok  ", what, got, want);
}

static void ay(int chip, int reg, int value)
{
    sound_ay_write(0, 0xFFFD, (uint8_t)(0xFF - chip));
    sound_ay_write(0, 0xFFFD, (uint8_t)reg);
    sound_ay_write(0, 0xBFFD, (uint8_t)value);
}

static void fm(int chip, int reg, int value)
{
    sound_ay_write(0, 0xFFFD, (uint8_t)(0xFB - chip));          /* FM on, no status */
    sound_ay_write(0, 0xFFFD, (uint8_t)reg);
    sound_ay_write(0, 0xBFFD, (uint8_t)value);
}

static void saa(int reg, int value) { sound_saa(0, true, (uint8_t)reg); sound_saa(0, false, (uint8_t)value); }

static void ramp(void) { for (int i = 0; i < 64; i++) sound_dac(i * 1108, 2, i & 1 ? 0xFF : 0); }

/* 50 frames; how many samples */
static int record(void (*frame)(void))
{
    int n = 0;
    for (int i = 0; i < 50; i++) {
        if (frame) frame();
        sound_frame_end();
        n += sound_render(pcm + 2 * n);
    }
    return n;
}

static double pitch(int n, int side)
{
    double first = -1, last = 0;
    int count = 0;
    for (int i = n / 5; i < n - 1; i++) {
        const double a = pcm[2 * i + side], b = pcm[2 * i + 2 + side];
        if (a < 0 && b >= 0) {
            last = i + a / (a - b);
            if (first < 0) first = last; else count++;
        }
    }
    return count ? count * 44100. / (last - first) : 0;
}

static int swing(int n, int side)
{
    int low = 40000, high = -40000;
    for (int i = n / 2; i < n; i++) {
        if (pcm[2 * i + side] < low) low = pcm[2 * i + side];
        if (pcm[2 * i + side] > high) high = pcm[2 * i + side];
    }
    return high - low;
}

static void buzz(void)                  /* EAR up and down 20 times a frame */
{
    for (int i = 0; i < 40; i++) sound_fe((int)(zx.frame_t * i / 40), i & 1 ? 0 : 0x10);
}

int main(void)
{
    double loud;
    int n;
    zx.fb = fb;
    zx_init(ZX_48, rom);
    n = record(NULL);
    expect("samples in 50 frames, 48K", n, 50 * 69888 * 44100. / 3500000, 1);
    n = record(buzz);
    expect("beeper, Hz", pitch(n, 0), 20 * 3500000. / 69888, 0.5);

    zx_init(ZX_128, rom);
    sound_set(SOUND_ABC, true);
    n = record(NULL);
    expect("samples in 50 frames, 128K", n, 50 * 70908 * 44100. / 3546900, 1);
    ay(0, 7, 0x3E); ay(0, 0, 252); ay(0, 8, 15);
    n = record(NULL);
    loud = swing(n, 0);
    expect("AY tone A, period 252, Hz", pitch(n, 0), 1773450. / 16 / 252, 0.5);
    expect("nothing of A on the right", swing(n, 1), 0, 2);
    ay(0, 8, 0); ay(1, 7, 0x3B); ay(1, 4, 100); ay(1, 10, 15);
    n = record(NULL);
    expect("second chip's C, period 100, Hz", pitch(n, 1), 1773450. / 16 / 100, 0.5);
    expect("nothing of C on the left", swing(n, 0), 0, 2);
    ay(1, 10, 0); ay(0, 7, 0x3F); ay(0, 8, 16); ay(0, 11, 70); ay(0, 12, 0); ay(0, 13, 14);
    n = record(NULL);
    expect("envelope 14 as a triangle, Hz", pitch(n, 0), 1773450. / 256 / 70 / 2, 0.5);
    ay(0, 13, 8);
    n = record(NULL);
    expect("envelope 8 as a saw, Hz", pitch(n, 0), 1773450. / 256 / 70, 0.5);
    ay(0, 13, 0);
    n = record(NULL);
    expect("envelope 0 ends in silence", swing(n, 0), 0, 2);
    /* 600 frames with nobody listening, then one: the sound is that of now */
    for (int i = 0; i < 600; i++) { sound_fe(100, i & 1 ? 0 : 0x10); sound_frame_end(); }
    n = 0;
    for (int i; (i = sound_render(pcm)); n++) expect("samples in a frame after a backlog", i, 70908 * 44100. / 3546900, 1);
    expect("frames to play after a backlog", n, 1, 0);
    expect("events lost", sound_lost, 0, 0);

    /* a DAC on the right: 32 squares a frame */
    zx_init(ZX_128, rom);
    n = record(ramp);
    expect("DAC, Hz", pitch(n, 1), 32 * 3546900. / 70908, 1);
    expect("DAC, nothing on the left", swing(n, 0), 0, 2);

    /* YM2203: chip 1, channel 1, algorithm 7, only the last operator sounds: fnum * clock / 72 * 2^(block - 1) / 2^20 */
    sound_set(SOUND_ABC, TS_FM);
    zx_init(ZX_128, rom);
    for (int i = 0; i < 4; i++) { fm(1, 0x40 + i * 4, i == 3 ? 0 : 127); fm(1, 0x30 + i * 4, 1); fm(1, 0x50 + i * 4, 31); fm(1, 0x60 + i * 4, 0); fm(1, 0x70 + i * 4, 0); fm(1, 0x80 + i * 4, 0); }
    fm(1, 0xB0, 7); fm(1, 0xA4, 4 << 3 | 1083 >> 8); fm(1, 0xA0, 1083 & 0xFF); fm(1, 0x28, 0xF0);
    n = record(NULL);
    expect("FM, fnum 1083 in block 4, Hz", pitch(n, 0), 1083. * 3546800 / 72 * 8 / 1048576, 1);
    expect("one FM voice as loud as one of the AY", swing(n, 0) / loud, 1, 0.3);
    expect("FM is on both sides", swing(n, 0) - swing(n, 1), 0, 2);
    sound_ay_write(0, 0xFFFD, 0xFE);
    n = record(NULL);
    expect("FM's DAC off", swing(n, 0), 0, 2);
    /* its timer A, of 1000 steps of 72: seen between 72000 and a little after, and gone when told to */
    zx.frames = 10;
    fm(0, 0x24, 6); fm(0, 0x25, 0); fm(0, 0x27, 5);
    sound_ay_write(0, 0xFFFD, 0xF9);
    expect("timer A before its time", sound_ay_read(1), 0, 0);
    zx.frames++;
    expect("timer A a T-state early", sound_ay_read(72000 - 70908 - 1), 0, 0);
    expect("timer A", sound_ay_read(72000 - 70908), 1, 0);
    sound_ay_write(1100, 0xFFFD, 0x27); sound_ay_write(1100, 0xBFFD, 0x15);
    expect("timer A's flag taken back", sound_ay_read(1101), 0, 0);
    sound_ay_write(0, 0xFFFD, 0xFF);

    /* SAA1099: channel 0, octave 4, offset 100, left only: 15625 * 2^4 / (511 - 100) */
    zx_init(ZX_128, rom);
    saa(0x1C, 1); saa(0x00, 0x0F); saa(0x08, 100); saa(0x10, 4); saa(0x14, 1);
    n = record(NULL);
    expect("SAA1099, Hz", pitch(n, 0), 15625. * 16 / (511 - 100), 2);
    expect("SAA1099, nothing on the right", swing(n, 1), 0, 2);
    expect("events lost", sound_lost, 0, 0);
    printf("%s: sound\n", failed ? "FAIL" : "PASS");
    return failed != 0;
}
