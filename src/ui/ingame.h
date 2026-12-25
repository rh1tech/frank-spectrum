/*
 * frank-spectrum — cards over the paused machine: a title and a list of lines to
 * choose from, as many of them one after the other as a menu needs.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SHOT_W 320
#define SHOT_H 240

typedef struct {
    const char *title;                       /* in the Spectrum's letters */
    const char *sub;                         /* below it, or NULL */
    int n;
    const char *(*text)(int i);              /* "left" or "left\tright" */
    const uint8_t *(*shot)(int i);           /* another picture behind it for that line, or NULL: the machine's */
    const char *esc;                         /* what Esc does; NULL: "back" */
} card_t;

enum { CARD_BACK = -1, CARD_QUIT = -2, CARD_FILES = -3 };

/* shot: SHOT_W x SHOT_H of the Spectrum's colours (0..15) */
void card_open(const uint8_t *shot);
/* the chosen line, or CARD_*; sel: the one chosen first */
int card_run(const card_t *c, int sel);
/* only drawn, for something that takes a while */
void card_show(const card_t *c);
/* a number, a digit at a time; CARD_BACK or CARD_QUIT */
int card_number(const char *title, const char *sub, int value, int max);
/* a line of text into s, typed or picked from the letters below it; false: left as it was */
bool card_line(const char *title, const char *sub, char *s, int size);
void card_close(void);                       /* faded out, if there was one */
