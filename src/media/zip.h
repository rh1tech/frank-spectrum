/*
 * frank-spectrum: ZIP files: what is in one, and that taken out
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_ZIP_H
#define FRANK_ZIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char name[160];                 /* with its folders */
    uint32_t size, packed, crc, at;
    uint16_t method;                /* 0 stored, 8 deflated: others cannot be read */
} zip_entry_t;

/* the whole file in memory. *pos: 0 at first; false: there are no more, or it is no ZIP. Folders are left out. */
bool zip_next(const uint8_t *data, size_t size, uint32_t *pos, zip_entry_t *e);
/* to: e->size bytes; false: it is broken, or packed in some other way */
bool zip_unpack(const uint8_t *data, size_t size, const zip_entry_t *e, uint8_t *to);

#endif
