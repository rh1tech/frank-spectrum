/*
 * frank-spectrum: ZX Net's lines by a Netcard: to and from another machine through a relay (tools/zxnet-relay.py)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The card's UDP sockets have a port of their own choice, so two cards cannot find each other: the relay does that.
 * A datagram there is "ROOM LINE"; what comes back is the line, or "!" and a word of the relay's.
 */
#ifndef FRANK_RELAY_H
#define FRANK_RELAY_H

#include <stdbool.h>
#include <stdint.h>

enum { RELAY_PORT = 1982 };
/* server: HOST or HOST:PORT; NULL or "": none. Who names the same room is connected. */
void relay_set(const char *server, const char *room);
void relay_tick(uint32_t ms, void (*line)(const char *s));
bool relay_send(const char *line);          /* false: not now */
const char *relay_text(void);

#endif
