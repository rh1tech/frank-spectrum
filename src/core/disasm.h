/*
 * frank-spectrum: Z80 machine code as text
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_DISASM_H
#define FRANK_DISASM_H

#include <stdbool.h>
#include <stdint.h>

/* the instruction at pc in Zilog's words, numbers as #1234; how many bytes it has */
int disasm(char out[24], uint16_t pc, uint8_t (*peek)(uint16_t));

#endif
