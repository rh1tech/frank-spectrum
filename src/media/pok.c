/*
 * frank-spectrum: cheats, .POK files: "N" a name, "M" and "Z" (the last) a poke as
 * bank, address, value (256: ask), original; "Y" the end
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>
#include "pok.h"
#include "zx.h"

static bool number(const uint8_t **p, const uint8_t *end, unsigned *v)
{
    while (*p < end && (**p == ' ' || **p == '\t')) (*p)++;
    if (*p >= end || **p < '0' || **p > '9') return false;
    for (*v = 0; *p < end && **p >= '0' && **p <= '9' && *v < 100000; (*p)++) *v = *v * 10 + **p - '0';
    return true;
}

bool pok_parse(pok_t *k, const uint8_t *p, size_t size)
{
    const uint8_t *const end = p + size;
    memset(k, 0, sizeof *k);
    while (p < end) {
        const uint8_t *eol = p, *q = p + 1;
        while (eol < end && *eol != '\n' && *eol != '\r') eol++;
        if (eol > p) switch (*p) {
        case 'N': case 'n':
            if (k->cheats < POK_CHEATS) {
                char *const name = k->cheat[k->cheats].name;
                size_t n = 0;
                while (q < eol && *q == ' ') q++;
                for (; q < eol && n + 1 < sizeof k->cheat[0].name; q++) name[n++] = *q >= 32 && *q < 127 ? (char)*q : '?';
                k->cheat[k->cheats++].asks = -1;
            }
            break;
        case 'M': case 'm': case 'Z': case 'z': {
            unsigned bank, address, value, was = 0;
            if (!k->cheats || k->pokes >= POK_POKES || !number(&q, eol, &bank) || !number(&q, eol, &address) || !number(&q, eol, &value)) break;
            number(&q, eol, &was);
            if (address > 0xFFFF) break;
            k->poke[k->pokes].cheat = (uint8_t)(k->cheats - 1);
            k->poke[k->pokes].bank = (uint8_t)(bank & 15);
            k->poke[k->pokes].address = (uint16_t)address;
            k->poke[k->pokes].value = (uint8_t)value;
            k->poke[k->pokes].was = (uint8_t)was;
            if (value > 255) k->cheat[k->cheats - 1].asks = k->pokes;
            k->pokes++;
            break;
        }
        case 'Y': case 'y': return k->cheats > 0;
        default: break;
        }
        p = eol;
        while (p < end && (*p == '\n' || *p == '\r')) p++;
    }
    return k->cheats > 0;
}

static uint8_t *place(const pok_t *k, int i)
{
    const uint16_t a = k->poke[i].address;
    if (a < 0x4000) return NULL;
    if ((k->poke[i].bank & 8) || !zx.model->paged) return zx.wr[a >> 13] ? zx.wr[a >> 13] + (a & 0x1FFF) : NULL;
    return zx_bank(k->poke[i].bank & 7) + (a & 0x3FFF);
}

void pok_set(pok_t *k, int cheat, bool on)
{
    if (cheat < 0 || cheat >= k->cheats || k->cheat[cheat].on == on) return;
    k->cheat[cheat].on = on;
    if (on) {
        for (int i = 0; i < k->pokes; i++) if (k->poke[i].cheat == cheat) {
            uint8_t *const to = place(k, i);
            if (to) { k->poke[i].was = *to; *to = k->poke[i].value; }
        }
    } else for (int i = k->pokes - 1; i >= 0; i--) if (k->poke[i].cheat == cheat) {
        uint8_t *const to = place(k, i);
        if (to) *to = k->poke[i].was;
    }
}
