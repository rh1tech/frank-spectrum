/*
 * frank-spectrum — the welcome screen: a rubber-key Spectrum and its cassette
 * recorder turning in wireframe, the border striped as a loading tape does it.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>

typedef struct {
    const char *board, *version;
    const char *clocks;     /* "504 / 168 / 126 MHz" (CPU, PSRAM, flash) */
    const char *machine;    /* the one that starts: "Spectrum 128K" */
    const char *notice;     /* a line in red, or NULL */
} welcome_ctx_t;

/* Until a button or about seven seconds; faded out. True: a button ended it */
bool welcome_run(const welcome_ctx_t *c);
