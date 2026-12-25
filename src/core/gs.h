/*
 * frank-spectrum: a General Sound: a Z80 of its own at 12 MHz, its memory, and four DACs
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Its time is in its own T-states, and is never ahead of what gs_until() says the machine's is. So it can run
 * on the other core, and what it does is still the same every time: before a port is used, it is brought up to then.
 */
#ifndef FRANK_GS_H
#define FRANK_GS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GS_HZ 12000000

bool gs_plug(const uint8_t *rom, uint8_t *ram, size_t ram_size);   /* 32 KB, which stay; 512 KB to 2 MB */
void gs_unplug(void);                       /* its memory can go then */
void gs_reset(void);
/* the machine's side */
void gs_until(uint32_t t);                  /* T-states since the reset; it may run to there */
int32_t gs_behind(void);                    /* so many are left */
void gs_text(char *to, size_t n);            /* how it is, for a developer */
uint8_t gs_in(uint16_t port);               /* #B3, #BB; only when it is not behind */
void gs_out(uint16_t port, uint8_t value);
/* the other side: a slice of at most 27 us of its time; false: nothing to do */
bool gs_run(void);
/* the sound, as chips_add() */
void gs_add(int16_t *out, int n, uint32_t rate);

#endif
