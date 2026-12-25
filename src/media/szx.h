/*
 * frank-spectrum: snapshots, SZX (ZX-State 1.5), in and out
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_SZX_H
#define FRANK_SZX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int szx_model(const uint8_t *data, size_t size);            /* ZX_*, or -1 */
bool szx_load(const uint8_t *data, size_t size);            /* into that model after its reset */
/* the machine as it is between two frames; model: which it is. put() false stops it */
bool szx_save(int model, bool (*put)(const void *data, size_t n));

/* 16 KB for an Interface 2's cartridge in one; NULL: it is passed over */
extern uint8_t *szx_if2;

#endif
