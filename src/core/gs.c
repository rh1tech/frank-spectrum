/*
 * frank-spectrum: a General Sound (see gs.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 0000 ROM; 4000 the second 16 KB of RAM; 8000 a page of 32 KB: 0 is the ROM, 1 the RAM's first. A read from 6000
 * to 7FFF is what a DAC gets, too. INT comes at 37.5 kHz.
 */
#include <stdio.h>
#include <string.h>
#include "gs.h"
#include "z80_core.h"

enum { PERIOD = GS_HZ / 37500, RING = 4096 };       /* 4096 of the 37.5 kHz: 109 ms */

int gs_z80_run(z80_t *z, int cycles);
uint8_t *gs_page[8], *gs_read_page[8], *gs_write_page[8];

static z80_t cpu;
static const uint8_t *rom;
static uint8_t *ram;
static size_t mask;
static uint8_t volume[4], dac[4], page;
static volatile uint8_t status, command, to_card, from_card;
static volatile uint32_t until, done;
static volatile bool stopped, running;  /* gs_reset() against gs_run() on the other core */
static int over, in_period;             /* T-states run too far; into the time between two INTs */
static int16_t *ring;                   /* left and right */
static volatile uint32_t made, used;
static uint32_t part;                   /* of a step of the ring's, in 65536ths */

static void map(void)
{
    uint8_t *const high = page ? ram + (((size_t)page - 1) * 32768 & mask) : (uint8_t *)rom;
    for (int i = 0; i < 4; i++) {
        gs_page[4 + i] = gs_read_page[4 + i] = high + i * 8192;
        gs_write_page[4 + i] = page ? high + i * 8192 : NULL;
    }
}

uint8_t gs_read(uint16_t a)
{
    const uint8_t v = gs_page[a >> 13][a & 0x1FFF];
    dac[a >> 8 & 3] = v;                /* only 6000 to 7FFF comes here */
    return v;
}
void gs_write(uint16_t a, uint8_t v) { (void)a; (void)v; }

uint8_t gs_port_in(uint16_t port)
{
    switch (port & 15) {
    case 1: return command;
    case 2: status &= 0x7F; return to_card;
    case 4: return status;
    case 5: status &= 0xFE; return 0xFF;
    case 10: status = (uint8_t)((status & 0x7F) | page << 7); return 0xFF;
    case 11: status = (uint8_t)((status & 0xFE) | (volume[0] >> 5 & 1)); return 0xFF;
    default: return 0xFF;
    }
}

void gs_port_out(uint16_t port, uint8_t v)
{
    switch (port & 15) {
    case 0: page = v & 63; map(); break;
    case 2: status &= 0x7F; break;
    case 3: from_card = v; status |= 0x80; break;
    case 5: status &= 0xFE; break;
    case 6: case 7: case 8: case 9: volume[(port & 15) - 6] = v & 63; break;
    case 10: case 11: gs_port_in(port); break;
    default: break;
    }
}

uint8_t gs_in(uint16_t port)
{
    if (port & 8) return status | 0x7E;         /* #BB */
    status &= 0x7F;
    return from_card;
}

void gs_out(uint16_t port, uint8_t v)
{
    if (port & 8) { command = v; status |= 1; }
    else { to_card = v; status |= 0x80; }
}

void gs_until(uint32_t t) { __atomic_store_n(&until, t, __ATOMIC_RELEASE); }
void gs_text(char *to, size_t n)
{
    snprintf(to, n, "PC %04X SP %04X, page %u, status %02X, command %02X, volumes %u %u %u %u, %lu samples, %ld behind",
             cpu.pc.w, cpu.sp.w, page, status, command, volume[0], volume[1], volume[2], volume[3], (unsigned long)made, (long)gs_behind());
}
int32_t gs_behind(void) { return ram ? (int32_t)(until - __atomic_load_n(&done, __ATOMIC_ACQUIRE)) : 0; }

/* the first two are on the left, the others on the right, and half of each on the other side */
static void mix(void)
{
    int c[4], l, r;
    for (int i = 0; i < 4; i++) c[i] = volume[i] * (dac[i] - 128);
    l = c[0] + c[1];
    r = c[2] + c[3];
    ring[made % RING * 2] = (int16_t)((l + r / 2) / 2);
    ring[made % RING * 2 + 1] = (int16_t)((r + l / 2) / 2);
    __atomic_store_n(&made, made + 1, __ATOMIC_RELEASE);
}

static bool slice(void)
{
    const int32_t left = gs_behind();
    int n = PERIOD - in_period;
    if (left <= 0) return false;
    if (n > left) n = left;
    if (n > over) over = -gs_z80_run(&cpu, n - over);
    else over -= n;
    in_period += n;
    if (in_period >= PERIOD) {
        in_period = 0;
        mix();
        cpu.irq = Z80_IRQ(0xFF);
    }
    __atomic_store_n(&done, done + (uint32_t)n, __ATOMIC_RELEASE);
    return true;
}

bool gs_run(void)
{
    bool some = false;
    __atomic_store_n(&running, true, __ATOMIC_SEQ_CST);
    if (!__atomic_load_n(&stopped, __ATOMIC_SEQ_CST)) some = slice();
    __atomic_store_n(&running, false, __ATOMIC_RELEASE);
    return some;
}

void gs_reset(void)
{
    if (!ram) return;
    __atomic_store_n(&stopped, true, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&running, __ATOMIC_SEQ_CST)) { }
    memset(&cpu, 0, sizeof cpu);
    cpu.irq_once = 1;
    gs_z80_reset(&cpu);
    memset(volume, 0, sizeof volume);
    memset(dac, 128, sizeof dac);
    status = command = to_card = from_card = page = 0;
    over = in_period = 0;
    until = done = 0;
    made = used = part = 0;
    for (int i = 0; i < 2; i++) {
        gs_page[i] = gs_read_page[i] = (uint8_t *)rom + i * 8192;
        gs_page[2 + i] = gs_read_page[2 + i] = gs_write_page[2 + i] = ram + 0x4000 + i * 8192;
        gs_write_page[i] = NULL;
    }
    gs_read_page[3] = NULL;
    map();
    __atomic_store_n(&stopped, false, __ATOMIC_SEQ_CST);
}

void gs_unplug(void)
{
    __atomic_store_n(&stopped, true, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&running, __ATOMIC_SEQ_CST)) { }
    ram = NULL;
}

extern void *(*disk_malloc)(size_t);
bool gs_plug(const uint8_t *r, uint8_t *m, size_t size)
{
    if (!ring && !(ring = disk_malloc(RING * 4))) return false;
    rom = r;
    mask = size - 1;
    memset(m, 0, size);
    ram = m;
    gs_reset();
    return true;
}

static int16_t add(int a, int b)
{
    a += b;
    return (int16_t)(a > 32767 ? 32767 : a < -32768 ? -32768 : a);
}

/* 37.5 kHz to the output's, a line from one to the next. Two frames of them are kept: what is there is not always
 * the same */
void gs_add(int16_t *out, int n, uint32_t rate)
{
    const uint32_t step = (uint32_t)(37500ull * 65536 / rate);
    uint32_t there;
    if (!ram || !n) return;
    there = __atomic_load_n(&made, __ATOMIC_ACQUIRE) - used;
    if (there > 3000) { used += there - 1500; there = 1500; }
    for (int i = 0; i < n && there > 1; i++) {
        const int16_t *const a = ring + used % RING * 2, *const b = ring + (used + 1) % RING * 2;
        out[i * 2] = add(out[i * 2], (a[0] * (int)(65536 - part) + b[0] * (int)part) >> 16);
        out[i * 2 + 1] = add(out[i * 2 + 1], (a[1] * (int)(65536 - part) + b[1] * (int)part) >> 16);
        part += step;
        used += part >> 16;
        there -= part >> 16;
        part &= 0xFFFF;
    }
}
