/*
 * frank-spectrum: what is drawn over the machine's own picture: a line of text for a
 * moment, and a keyboard for who has only a pad
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * It goes into the finished frame before it is shown; the ULA draws all of the next one
 * anew. Every display mode shows the lines used here: 24 to 263, 16 to 335 across.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "app.h"

extern const uint8_t rom_48[];

static uint8_t *fb;

static void box(int x, int y, int w, int h, int c)
{
    uint32_t *const hires = (uint32_t *)(void *)(fb + ZX_PICTURE);
    for (int i = y; i < y + h; i++) {
        memset(fb + i * ZX_STRIDE + x / 2, c * 0x11, (size_t)w / 2);
        hires[i * 2] = hires[i * 2 + 1] = 0;        /* a Timex's 512 across: not on these lines */
    }
}

static void text(int x, int y, const char *s, int ink, int paper)
{
    for (; *s; s++, x += 8) {
        const uint8_t *const g = rom_48 + 0x3D00 + ((uint8_t)*s < 32 || (uint8_t)*s > 127 ? 0 : *s - 32) * 8;
        for (int i = 0; i < 8; i++) for (int j = 0; j < 4; j++) {
            const int two = g[i] >> (6 - j * 2) & 3;
            fb[(y + i) * ZX_STRIDE + x / 2 + j] = (uint8_t)((two & 2 ? ink : paper) << 4 | (two & 1 ? ink : paper));
        }
    }
}

/* ---- a message ---- */

static char message[40];
static int message_left;

void overlay_say(const char *format, ...)
{
    va_list a;
    va_start(a, format);
    vsnprintf(message, sizeof message, format, a);
    va_end(a);
    message_left = 90;
}

/* ---- the keyboard ---- */

static const char *const caps[4][10] = {
    { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0" }, { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P" },
    { "A", "S", "D", "F", "G", "H", "J", "K", "L", "ENT" }, { "CAP", "Z", "X", "C", "V", "B", "N", "M", "SYM", "SPC" } };
static const uint8_t codes[4][10] = {
    { 0x30, 0x31, 0x32, 0x33, 0x34, 0x44, 0x43, 0x42, 0x41, 0x40 }, { 0x20, 0x21, 0x22, 0x23, 0x24, 0x54, 0x53, 0x52, 0x51, 0x50 },
    { 0x10, 0x11, 0x12, 0x13, 0x14, 0x64, 0x63, 0x62, 0x61, 0x60 }, { 0x00, 0x01, 0x02, 0x03, 0x04, 0x74, 0x73, 0x72, 0x71, 0x70 } };
static bool open;
static int row, col;
static uint8_t shifts;                              /* 1 CAPS, 2 SYMBOL: they stay for the next key */
static bool down;

bool overlay_keyboard(void) { return open; }
void overlay_keyboard_show(bool on) { open = on; shifts = 0; down = false; }

/* the pad's while it is shown: what is pressed now and what is new; the Spectrum's keys that are down, at most three */
int overlay_keyboard_pad(unsigned held, unsigned pressed, uint8_t keys[3])
{
    int n = 0;
    if (pressed & OVER_UP) row = (row + 3) % 4;
    if (pressed & OVER_DOWN) row = (row + 1) % 4;
    if (pressed & OVER_LEFT) col = (col + 9) % 10;
    if (pressed & OVER_RIGHT) col = (col + 1) % 10;
    if (pressed & OVER_CAPS) shifts ^= 1;
    if (pressed & OVER_SYMBOL) shifts ^= 2;
    if (pressed & OVER_PRESS) {
        if (codes[row][col] == 0x00) shifts ^= 1;
        else if (codes[row][col] == 0x71) shifts ^= 2;
        else down = true;
    }
    if (down && !(held & OVER_PRESS)) { down = false; shifts = 0; }
    if (!down) return shifts == 3 ? (keys[0] = 0x00, keys[1] = 0x71, 2) : 0;    /* both of them: extended mode */
    keys[n++] = codes[row][col];
    if (shifts & 1) keys[n++] = 0x00;
    if (shifts & 2) keys[n++] = 0x71;
    return n;
}

void overlay_draw(uint8_t *to)
{
    fb = to;
    if (open) {
        enum { X = 24, Y = 194, W = 30, H = 17 };
        box(X - 4, Y - 4, 10 * W + 6, 4 * H + 6, 0);
        for (int r = 0; r < 4; r++) for (int c = 0; c < 10; c++) {
            const bool here = r == row && c == col, on = (codes[r][c] == 0x00 && shifts & 1) || (codes[r][c] == 0x71 && shifts & 2);
            const int paper = here ? (down ? 14 : 13) : on ? 12 : 1, ink = here || on ? 0 : 15;
            box(X + c * W, Y + r * H, W - 2, H - 2, paper);
            text(X + c * W + 14 - (int)strlen(caps[r][c]) * 4, Y + r * H + 4, caps[r][c], ink, paper);
        }
    }
    if (message_left && message[0]) {
        const int w = (int)strlen(message) * 8, x = (ZX_W - w) / 2 & ~1;
        message_left--;
        box(x - 8, 32, w + 16, 16, 0);
        text(x, 36, message, 15, 0);
    }
}

void overlay_page(uint8_t *to, char rows[28][41], int bright)
{
    fb = to;
    box(12, 26, 328, 236, 0);
    for (int i = 0; i < 28; i++) text(16, 30 + i * 8 + (i > 5) * 2 + (i > 18) * 2, rows[i], i == bright ? 14 : i < 5 || i > 24 ? 13 : 15, 0);
}

void overlay_text(uint8_t *to, int x, int y, const char *s, int colour)
{
    fb = to;
    box(x, y - 1, (int)strlen(s) * 8, 10, 0);
    text(x, y, s, colour, 0);
}
