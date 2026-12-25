/*
 * frank-spectrum: a Timex cartridge, DCK
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_CARTRIDGE_H
#define FRANK_CARTRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* into the TC2068 that is there, then reset it. The data is used, not copied. */
bool cartridge_insert(uint8_t *data, size_t size);

#endif
