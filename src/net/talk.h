/*
 * frank-spectrum: talking with a server through the Netcard, line by line; these wait
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_TALK_H
#define FRANK_TALK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "netcard.h"

#ifdef __cplusplus
extern "C" {
#endif

/* called again and again while something is waited for: it ticks the card. False: whoever sits there wants no more */
extern bool (*talk_wait)(void);
extern char talk_why[96];                   /* what went wrong, for a person */
bool talk_fail(const char *format, ...) __attribute__((format(printf, 1, 2)));      /* false, always */

int  talk_open(net_kind_t kind, const char *host, int port);                /* -1: see talk_why */
bool talk_send(int s, const void *p, size_t n);
int  talk_some(int s, void *p, size_t n, uint32_t ms);                      /* what there is; 0: closed there; -1: nothing in that time */
bool talk_line(int s, char *line, size_t n, uint32_t ms);                   /* without its end */

typedef struct { uint8_t *p; size_t n, room; } heap_t;                      /* bytes that become more; free(p) */
bool heap_add(heap_t *h, const void *p, size_t n);

#ifdef __cplusplus
}
#endif
#endif
