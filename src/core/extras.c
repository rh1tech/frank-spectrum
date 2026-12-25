/*
 * frank-spectrum: what one could plug in at the back, as far as it is only ports
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * zx.extras says what is there. The machine asks here first, and only if anything is.
 */
#include "gs.h"
#include "printer.h"
#include "zifi.h"
#include "zx.h"

/* ---- General Sound: what the time is there ---- */

static uint32_t gs_frames;          /* its T-states up to this frame's start; the rest of the division */
static uint64_t gs_rest;

static uint32_t gs_time(int t)
{
    if (t < 0) t = 0;
    return gs_frames + (uint32_t)(((uint64_t)t * GS_HZ + gs_rest) / zx.model->cpu_hz);
}

/* on the board the other core runs it, and is not far behind */
static void gs_wait(int32_t most)
{
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
    for (uint32_t n = 0; gs_behind() > most && n < 50000000; n++) __asm volatile("nop");
#else
    while (gs_behind() > most) gs_run();
#endif
}

void extra_reset(void)
{
    zx.plus_on = false;
    printer_reset();
    if (zx.extras & EXTRA_ZIFI) zifi_reset();
    gs_frames = 0;
    gs_rest = 0;
    if (zx.extras & EXTRA_GS) gs_reset();
}

ZX_FAST void extra_time(int t)
{
    if (!(zx.extras & EXTRA_GS) || zx.quiet) return;
    if (t < (int)zx.frame_t) { gs_until(gs_time(t)); return; }
    {
        const uint64_t all = (uint64_t)zx.frame_t * GS_HZ + gs_rest;
        gs_frames += (uint32_t)(all / zx.model->cpu_hz);
        gs_rest = all % zx.model->cpu_hz;
        gs_until(gs_frames);
        gs_wait(GS_HZ / 25);
    }
}

/* ---- ULAplus: #BF3B chooses, #FF3B has the value ---- */

static void plus_out(uint16_t port, uint8_t v, int t)
{
    if (port == 0xBF3B) { zx.plus_reg = v; return; }
    if (zx.plus_reg < 64) {
        /* green 3 bits, red 3, blue 2: its lowest is the two's OR */
        const unsigned g = v >> 5, r = v >> 2 & 7, b = (v & 3) << 1 | ((v & 3) != 0);
        zx.plus[zx.plus_reg] = v;
        zx.plus_rgb[zx.plus_reg] = (uint16_t)((r << 1 | r >> 2) << 8 | (g << 1 | g >> 2) << 4 | b << 1 | b >> 2);
    } else if ((zx.plus_reg & 0xC0) == 0x40 && zx.plus_on != (v & 1)) {
        ula_run(t + 1);
        zx.plus_on = v & 1;
    }
}

/* Covox: #FB, a Scorpion's printer port #DD. SounDrive: #0F and #1F left, #4F and #5F right; its other
 * jumpers' setting is #F1, #F3, #F9, #FB. */
static int dac(uint16_t port)
{
    if (zx.model->paging == PAGING_SCORPION && (port & 0xFF) == 0xDD) return 4;
    switch (port & 0xFF) {
    case 0x0F: case 0xF1: return 0;
    case 0x1F: case 0xF3: return 1;
    case 0x4F: case 0xF9: return 2;
    case 0x5F: return 3;
    case 0xFB: return 4;
    default: return -1;
    }
}

bool extra_out(uint16_t port, uint8_t v, int t)
{
    if (zx.quiet && zx.extras & EXTRA_GS && (port & 0xF7) == 0xB3) return true;
    if (zx.extras & EXTRA_GS && (port & 0xF7) == 0xB3) {
        gs_until(gs_time(t));
        gs_wait(0);
        gs_out(port, v);
        return true;
    }
    zx.io_t = t;
    if (zx.extras & EXTRA_SHADOW && shadow_out(port, v)) return true;
    if (zx.extras & EXTRA_ZIFI && zifi_port(port)) { if (!zx.quiet) zifi_out(port, v); return true; }
    if (zx.extras & EXTRA_ULAPLUS && (port | 0x4000) == 0xFF3B) { plus_out(port, v, t); return true; }
    /* a DAC at #FB: the printer would take its samples for orders */
    if (zx.extras & EXTRA_PRINTER && !(port & 4) && !(zx.extras & EXTRA_DAC && dac(port) >= 0)) { if (!zx.quiet) printer_out(t, v); return true; }
    if (zx.extras & EXTRA_DAC && !zx.dos) {
        const int which = dac(port);
        if (which == 4) for (int i = 0; i < 4; i++) sound_dac(t, i, v);
        else if (which >= 0) sound_dac(t, which, v);
        if (which >= 0) return true;
    }
    if (zx.extras & EXTRA_SAA && (port & 0xFF) == 0xFF && !zx.dos) {
        sound_saa(t, port & 0x100, v);
        return true;
    }
    return false;
}

bool extra_in(uint16_t port, int t, uint8_t *v)
{
    if (zx.extras & EXTRA_GS && (port & 0xF7) == 0xB3) {
        if (zx.quiet) { *v = 0xFF; return true; }
        gs_until(gs_time(t));
        gs_wait(0);
        *v = gs_in(port);
        return true;
    }
    zx.io_t = t;
    if (zx.extras & EXTRA_SHADOW && shadow_in(port, v)) return true;
    if (zx.extras & EXTRA_ZIFI && zifi_port(port)) { *v = zx.quiet ? 0 : zifi_in(port); return true; }
    if (zx.extras & EXTRA_ULAPLUS && port == 0xFF3B) { *v = zx.plus_reg < 64 ? zx.plus[zx.plus_reg] : zx.plus_on; return true; }
    if (zx.extras & EXTRA_PRINTER && !(port & 4) && !(zx.extras & EXTRA_DAC && dac(port) >= 0)) { *v = printer_in(t); return true; }
    if (zx.extras & EXTRA_MOUSE && (port & 0xFF) == 0xDF && !zx.dos) {
        if ((port & 0x0500) == 0x0000) *v = (uint8_t)(0xFF ^ (zx.mouse_buttons & 7));      /* #FADF */
        else if ((port & 0x0500) == 0x0100) *v = zx.mouse_x;                                /* #FBDF */
        else if ((port & 0x0500) == 0x0500) *v = zx.mouse_y;                                /* #FFDF */
        else return false;
        return true;
    }
    return false;
}
