/*
 * frank-spectrum: the snow, against Weiv's table
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * One opcode fetch, at every T-state round a pair of cells, with I at contended
 * memory or not: which cells of the picture are not what they should be.
 */
#include <stdio.h>
#include <string.h>
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), clean[ZX_STRIDE * ZX_H], rom[32768];
static int failed, total;

static void picture(int bank, int seed)
{
    for (int i = 0; i < 0x1B00; i++) zx_ram[bank][i] = (uint8_t)((i * 167 + (i >> 7) * 31 + seed) & (i < 0x1800 ? 0xFF : 0x7F));
}

static void cell(uint8_t out[4], int bank, int bitmap, int attribute)
{
    const uint8_t v = zx_ram[bank][bitmap], a = zx_ram[bank][attribute];
    for (int i = 0; i < 8; i++) {
        const int c = v << i & 0x80 ? (a & 7) | (a >> 3 & 8) : a >> 3 & 15;
        if (i & 1) out[i / 2] |= (uint8_t)c; else out[i / 2] = (uint8_t)(c << 4);
    }
}

/* i: the register; from: the bank snow has to come from, 0: none */
static void round_the_pair(int y, int pair, uint8_t i, uint8_t paging, int from, uint16_t pc)
{
    const int g = zx.model->contend_t + zx.late + y * zx.model->line_t + pair * 8;
    const int bitmap = (y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2 | pair * 2, attribute = 0x1800 + y / 8 * 32 + pair * 2;

    for (int k = -4; k < 4; k++) for (int r = 0; r < 256; r += 51) {
        uint8_t want[8];
        const uint8_t *const at = fb + (y + ZX_BORDER_Y) * ZX_STRIDE + (pair * 2 + 6) * 4;

        zx.locked = false;
        zx.cpu.i = i;
        zx_page(paging);
        zx_map();
        zx_poke(pc, 0);
        zx.cpu.pc.w = pc;
        zx.cpu.r = (uint8_t)r;
        zx.cpu.state = 0;
        zx.cpu.irq = 0;
        ula_frame_start();
        zx.end = g + k + 1;
        z80_core_run(&zx.cpu, 1);
        ula_run((int)zx.frame_t);

        memcpy(clean, fb, sizeof clean);
        {
            const int shown = zx.model->paged && paging & 8 ? 7 : 5;
            cell(want, shown, bitmap, attribute);
            cell(want + 4, shown, bitmap + 1, attribute + 1);
            if (from && k == -1) cell(want, from, (bitmap & ~0x7F) | (r & 0x7F), (attribute & ~0x7F) | (r & 0x7F));
            if (from && k == 1) memcpy(want + 4, want, 4);
        }
        total++;
        if (memcmp(at, want, 8) && failed++ < 10)
            printf("%s: I %02X, #7FFD %02X, R %02X, fetch at G%+d, line %d: not the cells of the table\n", zx.model->id, i, paging, r, k, y);
    }
}

int main(void)
{
    zx.fb = fb;
    zx_init(ZX_48, rom);
    picture(5, 0);
    for (int late = 0; late < 2; late++) {
        zx_set_late(late);
        for (int y = 0; y < 192; y += 19) for (int pair = 0; pair < 16; pair += 5) {
            round_the_pair(y, pair, 0x40, 0, 5, 0x8000);
            round_the_pair(y, pair, 0x7F, 0, 5, 0x8000);
            round_the_pair(y, pair, 0x3F, 0, 0, 0x8000);
            round_the_pair(y, pair, 0x80, 0, 0, 0x8000);
        }
    }
    zx_init(ZX_128, rom);
    for (int bank = 1; bank < 8; bank += 2) picture(bank, bank * 77);
    for (int y = 3; y < 192; y += 37) for (int top = 0; top < 8; top++) for (int screen = 0; screen < 2; screen++) {
        /* I at bank 5: the bank on show. At the top's: 1 and 3 give 1 or 3, 5 and 7 give 5 or 7 */
        round_the_pair(y, 6, 0x50, (uint8_t)(top | screen << 3), screen ? 7 : 5, 0x8000);
        round_the_pair(y, 6, 0xD0, (uint8_t)(top | screen << 3), top & 1 ? (top & 4) + 1 + 2 * screen : 0, 0x8000);
    }
    zx_init(ZX_PENTAGON, rom);
    printf("%s: snow, %d fetches, %d wrong\n", failed ? "FAIL" : "PASS", total, failed);
    return failed != 0;
}
