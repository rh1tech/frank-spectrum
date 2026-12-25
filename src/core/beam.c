/*
 * frank-spectrum: the beam (see beam.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>
#include "beam.h"
#include "zx.h"

int beam_colour(int what) { static const uint8_t c[8] = { 0, 10, 12, 14, 13, 11, 15, 15 }; return c[what & 7]; }

void beam_count(const uint8_t *trace, unsigned n[8])
{
    memset(n, 0, 8 * sizeof *n);
    for (unsigned t = 0; t < zx.frame_t; t++) n[trace[t] & 7]++;
}

void beam_draw(uint8_t *fb, const uint8_t *trace, int now)
{
    const zx_model_t *const m = zx.model;
    const int first = m->paper_t + zx.late - ZX_BORDER_Y * m->line_t - ZX_BORDER_X / 2;
    const int beam_y = (now - first) / m->line_t, beam_x = (now - first) % m->line_t;
    for (int y = 0; y < ZX_H; y++) {
        uint8_t row[ZX_STRIDE];
        for (int x = 0; x < ZX_STRIDE; x++) {
            const int t = first + y * m->line_t + x;
            int two = 0;
            for (int i = 0; i < 2; i++) {
                int c = zx_pixel(fb, x * 4 + i * 2, y);
                if (c >= 16) c = zx_plus_near(c - 16);
                two = two << 4 | (c & 4 || (c & 3) == 3 ? 7 : 0);
            }
            row[x] = (uint8_t)(trace[t] ? beam_colour(trace[t]) * 0x11 : two);
        }
        memcpy(fb + y * ZX_STRIDE, row, ZX_STRIDE);
        memset(fb + ZX_PICTURE + y * 8, 0, 8);
    }
    if (now < first || beam_y >= ZX_H) return;
    /* its line, and where on it: past the right edge it is on its way back */
    for (int x = 0; x < ZX_STRIDE; x += 2) fb[beam_y * ZX_STRIDE + x] = 0xFF;
    if (beam_x < ZX_STRIDE) for (int y = beam_y - 5; y <= beam_y + 5; y++) if (y >= 0 && y < ZX_H) fb[y * ZX_STRIDE + beam_x] = 0xFF;
}
