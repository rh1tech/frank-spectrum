/*
 * frank-spectrum: cheats, .POK files
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_POK_H
#define FRANK_POK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { POK_CHEATS = 64, POK_POKES = 512 };
typedef struct {
    int cheats, pokes;
    struct { char name[40]; bool on; int asks; } cheat[POK_CHEATS];     /* asks: a poke whose value is the user's, or -1 */
    struct { uint8_t cheat, bank, value, was; uint16_t address; } poke[POK_POKES];  /* bank 8: what is there now */
} pok_t;

bool pok_parse(pok_t *p, const uint8_t *data, size_t size);
/* into the machine, or what was there back again */
void pok_set(pok_t *p, int cheat, bool on);

#endif
