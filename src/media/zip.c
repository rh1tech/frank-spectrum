/*
 * frank-spectrum: ZIP files (see zip.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>
#include "inflate.h"
#include "zip.h"

static uint32_t w16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t w32(const uint8_t *p) { return w16(p) | w16(p + 2) << 16; }

/* the central directory is announced at the end, before a comment of up to 64 KB; 0: there is none */
static uint32_t directory(const uint8_t *d, size_t size)
{
    if (size < 22) return 0;
    for (size_t at = size - 22, last = size > 22 + 65535 ? size - 22 - 65535 : 0;; at--) {
        if (w32(d + at) == 0x06054B50 && at + 22 + w16(d + at + 20) <= size) return w32(d + at + 16) < at ? w32(d + at + 16) : 0;
        if (at == last) return 0;
    }
}

bool zip_next(const uint8_t *d, size_t size, uint32_t *pos, zip_entry_t *e)
{
    uint32_t at = *pos ? *pos : directory(d, size);
    if (!at && !(size > 46 && w32(d) == 0x02014B50)) return false;
    while ((size_t)at + 46 <= size && w32(d + at) == 0x02014B50) {
        const uint8_t *const h = d + at;
        const uint32_t name = w16(h + 28), next = at + 46 + name + w16(h + 30) + w16(h + 32);
        const uint32_t n = name < sizeof e->name ? name : sizeof e->name - 1;
        if (next > size) return false;
        at = *pos = next;
        if (!name || h[46 + name - 1] == '/' || w16(h + 8) & 1) continue;       /* a folder, or encrypted */
        e->method = (uint16_t)w16(h + 10);
        e->crc = w32(h + 16);
        e->packed = w32(h + 20);
        e->size = w32(h + 24);
        e->at = w32(h + 42);
        memcpy(e->name, h + 46 + name - n, n);          /* the end of a name that is too long */
        e->name[n] = 0;
        return true;
    }
    return false;
}

bool zip_unpack(const uint8_t *d, size_t size, const zip_entry_t *e, uint8_t *to)
{
    const uint8_t *const h = d + e->at;
    size_t from;
    if ((size_t)e->at + 30 > size || w32(h) != 0x04034B50) return false;
    from = (size_t)e->at + 30 + w16(h + 26) + w16(h + 28);
    if (from > size || e->packed > size - from) return false;
    if (e->method == 0) {
        if (e->packed != e->size) return false;
        memcpy(to, d + from, e->size);
    } else if (e->method != 8 || inflate_raw(to, e->size, d + from, e->packed) != (long)e->size) return false;
    return crc32_of(0, to, e->size) == e->crc;
}
