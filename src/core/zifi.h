/*
 * frank-spectrum: ZiFi, a network card for the Spectrum's own programs
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What a program sees is an ESP8266 with Espressif's AT commands on a serial line, at any of three places:
 *   #xxEF, xx to #C7: ZiFi's own registers; #F8EF to #FFEF: a 16550; #FC3B and #FD3B: a ZX-Uno's UART.
 * The commands are answered here (borrowed/AtEmuCore), the connections are a Netcard's (netcard.h).
 */
#ifndef FRANK_ZIFI_H
#define FRANK_ZIFI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int year, month, day, hour, minute, second; } zifi_time_t;

bool zifi_open(void);                       /* EXTRA_ZIFI is for who has called it; false: no memory */
void zifi_close(void);
void zifi_reset(void);
void zifi_tick(uint32_t ms, const char *network, const zifi_time_t *now);     /* every frame; now: NULL if nobody knows */
static inline bool zifi_port(uint16_t port) { return (port & 0xFF) == 0xEF || port == 0xFC3B || port == 0xFD3B; }
void zifi_out(uint16_t port, uint8_t v);
uint8_t zifi_in(uint16_t port);
const char *zifi_text(void);

#ifdef __cplusplus
}
#endif
#endif
