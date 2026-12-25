/*
 * frank-spectrum: a FRANK Netcard (an ESP-01 with frank-netcard's AT commands): on a Wi-Fi network, with four sockets
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nothing here waits: bytes come in with netcard_bytes(), and netcard_tick() goes on from where it was.
 */
#ifndef FRANK_NETCARD_H
#define FRANK_NETCARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { char name[33], password[65]; } netcard_config_t;       /* no name: networks are only looked for */
enum { NETCARD_FOUND = 16, NETCARD_SOCKETS = 4 };
typedef struct { char name[33]; int dbm; bool open; } netcard_found_t;

/* write: queues bytes for the card; baud: the line's speed from now on, NULL: it stays at 115200 */
void netcard_start(const netcard_config_t *c, void (*write)(const void *p, size_t n), void (*baud)(uint32_t));
void netcard_stop(void);
void netcard_bytes(const uint8_t *p, size_t n);
void netcard_tick(uint32_t ms);
bool netcard_joined(void);
void netcard_fast(bool on);                 /* 921600 baud, for a while: the card forgets it only without power */
uint32_t netcard_ms(void);                  /* the time of the last tick */
const char *netcard_address(void);          /* its own, on the network; "" */
void netcard_scan(void);                    /* looks for networks */
int netcard_scanned(const netcard_found_t **list);      /* how many, the strongest first; -1: not done yet, -2: no answer */
const char *netcard_text(void);             /* how it is */

/* Sockets. room: bytes kept until they are taken; the card cannot be told to wait, so what is more is lost, and the
 * socket is closed then. The card checks no certificate of a TLS server. */
typedef enum { NET_TCP, NET_TLS, NET_UDP } net_kind_t;
int  net_open(net_kind_t kind, const char *host, int port, size_t room);    /* -1: none is free */
int  net_state(int s);                      /* 0: opening, 1: open, -1: refused, or closed from there; there may be bytes left */
int  net_send(int s, const void *p, int n); /* how many it takes now; a datagram is taken whole or not at all */
int  net_unsent(int s);
int  net_there(int s);                      /* bytes to take; of UDP, the next datagram's */
int  net_recv(int s, void *p, int n);       /* of UDP, one datagram, cut at n */
const char *net_why(int s);                 /* the card's word for why it did not open; "" */
bool net_lost(int s);                       /* it was more than there was room for */
void net_close(int s);

#ifdef __cplusplus
}
#endif
#endif
