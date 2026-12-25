/*
 * frank-spectrum: the ZX Printer
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_PRINTER_H
#define FRANK_PRINTER_H

#include <stdbool.h>
#include <stdint.h>

enum { PRINTER_LINES = 4096 };
void printer_reset(void);                   /* the paper stays */
void printer_out(int t, uint8_t value);
uint8_t printer_in(int t);
/* what is printed: 32 bytes a line, a bit 1 where the paper is burnt */
const uint8_t *printer_paper(int *lines);
void printer_tear(void);                    /* new paper */
bool printer_busy(void);

#endif
