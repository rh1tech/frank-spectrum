/*
 * frank-spectrum: snapshots, SNA, Z80 and SZX
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_SNAPSHOT_H
#define FRANK_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* the model it wants (ZX_*), or -1: not one of ours, or broken */
int snapshot_model(const char *name, const uint8_t *data, size_t size);
/* into the machine, which is of that model and has been reset */
bool snapshot_load(const char *name, const uint8_t *data, size_t size);

#endif
