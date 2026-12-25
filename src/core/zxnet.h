/*
 * frank-spectrum: Sinclair's network, as the Interface 1 has it, between two of these machines
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * On a real wire every bit is 40 T-states long and an answer has to come within three milliseconds. No serial line
 * is that fast: so the packet goes over whole. The machine that sends has its answers from here, at once; the packet
 * is kept, brought over, and given to the other machine bit by bit when that one listens.
 */
#ifndef FRANK_ZXNET_H
#define FRANK_ZXNET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* the Interface 1's port #F7, while #EF says that it is the network's; t: any clock of T-states */
void zxnet_reset(void);
void zxnet_out(uint32_t t, uint8_t v);
uint8_t zxnet_in(uint32_t t);           /* bit 0 */
void zxnet_control(uint8_t v);          /* an OUT to #EF: a 0 in bit 5 waits for the next byte */

/* The line between the two: text without a ~. send: false, there is no room now. The tick is one a frame. */
enum { ZXNET_LINE = 540 };
void zxnet_tick(uint32_t frame, bool (*send)(const char *line));
void zxnet_line(uint32_t frame, const char *line);
bool zxnet_there(uint32_t frame);       /* the other one has been heard of in the last seconds */
void zxnet_text(char *to, size_t size, uint32_t frame);

#endif
