/*
 * frank-spectrum: what a file is, as a Spectrum's screen shows it: a snapshot's or
 * a tape's picture, else its catalogue
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_ZXINFO_H
#define FRANK_ZXINFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { ZXF_OTHER, ZXF_SNA, ZXF_Z80, ZXF_SZX, ZXF_TAP, ZXF_TRD, ZXF_SCL, ZXF_FDI, ZXF_UDI, ZXF_DSK, ZXF_DCK, ZXF_AY, ZXF_POK, ZXF_RZX, ZXF_ROM, ZXF_MDR } zxf_kind_t;

typedef struct {
    uint8_t screen[6912];       /* as at #4000 */
    uint8_t border;
    char    what[48];           /* "Tape", "Snapshot, 128K" */
    char    title[40];          /* the name inside it, or "" */
    char    detail[96];         /* "12 blocks, 48 KB" */
    int     programs;           /* a TR-DOS disk without a "boot": how many BASIC programs it has; -1: it has one */
    char    run[9];             /* the first of them */
} zxinfo_t;

zxf_kind_t zxinfo_kind(const char *name);   /* by the name's end */
bool zxinfo_is_disk(zxf_kind_t k);          /* one that goes into a drive */
/* data: the file's first `have` bytes of `size`; font: the ROM's letters (#3D00) */
void zxinfo_parse(zxinfo_t *out, const char *name, const uint8_t *data, size_t have, size_t size, const uint8_t *font);

#endif
