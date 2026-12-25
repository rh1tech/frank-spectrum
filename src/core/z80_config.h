/*
 * frank-spectrum: z80-core's options (Z80_CONFIG_H; the assembler reads it too)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef ZX_Z80_CONFIG_H
#define ZX_Z80_CONFIG_H

#define Z80_PAGE_SHIFT  8               /* fine enough for TR-DOS's #3Dxx */
#define Z80_PAGE_HOLES  1
#define Z80_PAGE_TABLE  zx_fetch_page
#define Z80_READ_TABLE  zx_read_page
#define Z80_WRITE_TABLE zx_write_page
#define Z80_LIVE        1
#define Z80_BUS_TIME    1               /* the ULA stops the CPU in mid-instruction */
#define Z80_READ        zx_read
#define Z80_WRITE       zx_write
#define Z80_FETCH       zx_fetch
#define Z80_OPERAND     zx_operand
#define Z80_INTERNAL    zx_internal
#define Z80_IN          zx_in
#define Z80_OUT         zx_out
#define Z80_IFF         zx_iff
#define Z80_ACCEPT      zx_accept

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE && !defined(__ASSEMBLER__)
#define Z80_FAST __attribute__((section(".time_critical.z80_c")))
#endif

#endif
