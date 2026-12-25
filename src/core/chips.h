/*
 * frank-spectrum: the sound chips that are borrowed: an SAA1099, and the FM halves of a TurboSound FM's two YM2203
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_CHIPS_H
#define FRANK_CHIPS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
/* the machine's side: they take memory when first asked for */
bool chips_saa(void);
bool chips_fm(void);
/* the sound's side */
void chips_reset(void);
bool chips_any(void);
void chips_saa_write(bool address, uint8_t value);
void chips_fm_write(int chip, bool address, uint8_t value);
void chips_fm_on(bool on);              /* its DAC; it goes on counting without */
/* n more samples at 44100, each a left and a right one, added to these */
void chips_add(int16_t *out, int n);
#ifdef __cplusplus
}
#endif
#endif
