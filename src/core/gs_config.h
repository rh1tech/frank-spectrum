/*
 * frank-spectrum: z80-core's options for the second Z80, the General Sound's (the assembler reads it too)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef GS_Z80_CONFIG_H
#define GS_Z80_CONFIG_H

#define Z80_RUN_NAME    gs_z80_run
#define z80_core_accept gs_z80_accept
#define z80_core_reset  gs_z80_reset
#define Z80_PAGE_SHIFT  13
#define Z80_PAGE_HOLES  1
#define Z80_PAGE_TABLE  gs_page
#define Z80_READ_TABLE  gs_read_page
#define Z80_WRITE_TABLE gs_write_page
#define Z80_READ        gs_read
#define Z80_WRITE       gs_write
#define Z80_IN          gs_port_in
#define Z80_OUT         gs_port_out
#define Z80_ASM_SECTION .text.gs_z80    /* there is no SRAM for a second one */

#endif
