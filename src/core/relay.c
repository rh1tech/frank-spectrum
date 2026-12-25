/*
 * frank-spectrum: ZX Net by a Netcard (see relay.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "netcard.h"
#include "relay.h"

enum { LINE = 640 };
static struct { char server[64], room[17], said[41], s[LINE]; int sock; uint32_t again; } *r;

void relay_set(const char *server, const char *room)
{
    if (!server) server = "";
    if (!r) {
        if (!*server || !(r = disk_malloc(sizeof *r))) return;
        memset(r, 0, sizeof *r);
        r->sock = -1;
    }
    if (!strcmp(server, r->server) && !strcmp(room, r->room)) return;
    net_close(r->sock);
    r->sock = -1;
    r->said[0] = 0;
    snprintf(r->server, sizeof r->server, "%s", server);
    snprintf(r->room, sizeof r->room, "%s", room);
}

void relay_tick(uint32_t ms, void (*line)(const char *))
{
    int k;
    if (!r || !r->server[0]) return;
    if (r->sock >= 0 && net_state(r->sock) < 0) { net_close(r->sock); r->sock = -1; r->again = ms + 3000; }
    if (r->sock < 0) {
        char host[64];
        const char *const colon = strchr(r->server, ':');
        if (!netcard_joined() || (int32_t)(ms - r->again) < 0) return;
        snprintf(host, sizeof host, "%s", r->server);
        host[strcspn(host, ":")] = 0;
        r->sock = net_open(NET_UDP, host, colon ? atoi(colon + 1) : RELAY_PORT, 4096);
        r->again = ms + 3000;
        return;
    }
    while ((k = net_recv(r->sock, r->s, LINE - 1)) > 0) {
        r->s[k] = 0;
        if (r->s[0] == '!') snprintf(r->said, sizeof r->said, "%.40s", r->s + 1);
        else { r->said[0] = 0; line(r->s); }
    }
}

bool relay_send(const char *line)
{
    if (!r || r->sock < 0 || net_state(r->sock) != 1 || net_unsent(r->sock)) return false;
    const int k = snprintf(r->s, LINE, "%s %s", r->room, line);
    return k >= LINE || net_send(r->sock, r->s, k) == k;
}

const char *relay_text(void)
{
    static char t[80];
    if (!r || !r->server[0]) return "No relay is set";
    if (r->said[0]) snprintf(t, sizeof t, "Room %s: %s", r->room, r->said);
    else snprintf(t, sizeof t, net_state(r->sock) == 1 ? "Room %s" : "Room %s: not connected", r->room);
    return t;
}
