/*
 * frank-spectrum: what an RZX's beginning tells (see rzx.h); apart from the rest, which needs a machine
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>
#include "rzx.h"
#include "tapefile.h"


static bool is_rzx(const uint8_t *d, size_t n) { return n >= 10 && !memcmp(d, "RZX!", 4); }

static void name_of(char to[24], const uint8_t *body)
{
    memcpy(to, body, 20);
    to[20] = 0;
    for (int i = 19; i >= 0 && (!to[i] || to[i] == ' '); i--) to[i] = 0;
}

bool rzx_describe(const uint8_t *d, size_t n, char creator[24], char snapshot[8])
{
    size_t pos = 10;
    creator[0] = snapshot[0] = 0;
    if (!is_rzx(d, n)) return false;
    while (pos + 5 + 24 <= n) {
        const size_t length = le32(d + pos + 1);
        const uint8_t *const body = d + pos + 5;
        if (d[pos] == 0x10) name_of(creator, body);
        if (d[pos] == 0x30) { memcpy(snapshot, body + 4, 4); snapshot[4] = 0; }
        if (d[pos] == 0x30 || d[pos] == 0x80 || length < 5 || length > n - pos) break;
        pos += length;
    }
    return true;
}
