/*
 * z80-core - data accesses of the C sources: a page of the host's, or a call
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef Z80_BUS_H
#define Z80_BUS_H

#include "z80_core.h"

#ifdef Z80_READ_TABLE
extern uint8_t *Z80_READ_TABLE[];
#endif
#ifdef Z80_WRITE_TABLE
extern uint8_t *Z80_WRITE_TABLE[];
#endif
/* at: T-states from the start of the instruction to the access, for Z80_BUS_TIME */
static inline uint8_t rd(uint16_t a, int at)
{
#ifdef Z80_READ_TABLE
    const uint8_t *const page = Z80_READ_TABLE[a >> Z80_PAGE_SHIFT];
    if (page) return page[a & ((1u << Z80_PAGE_SHIFT) - 1)];
#endif
#if Z80_BUS_TIME
    return Z80_READ(a, at);
#else
    (void)at;
    return Z80_READ(a);
#endif
}
static inline void wr(uint16_t a, uint8_t v, int at)
{
#ifdef Z80_WRITE_TABLE
    uint8_t *const page = Z80_WRITE_TABLE[a >> Z80_PAGE_SHIFT];
    if (page) { page[a & ((1u << Z80_PAGE_SHIFT) - 1)] = v; return; }
#endif
#if Z80_BUS_TIME
    Z80_WRITE(a, v, at);
#else
    (void)at;
    Z80_WRITE(a, v);
#endif
}
/* n T-states in which no more than an address is on the bus */
static inline void internal(uint16_t a, int at, int n)
{
#if Z80_BUS_TIME
    if (!Z80_READ_TABLE[a >> Z80_PAGE_SHIFT]) Z80_INTERNAL(a, at, n);
#else
    (void)a; (void)at; (void)n;
#endif
}

#endif /* Z80_BUS_H */
