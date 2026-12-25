/*
 * frank-spectrum: talking with a server (see talk.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "talk.h"

enum { ROOM = 128 * 1024 };
static bool no_wait(void) { return false; }
bool (*talk_wait)(void) = no_wait;
char talk_why[96];

bool talk_fail(const char *format, ...)
{
    va_list a;
    va_start(a, format);
    vsnprintf(talk_why, sizeof talk_why, format, a);
    va_end(a);
    return false;
}

static bool passed(uint32_t since, uint32_t ms) { return netcard_ms() - since > ms; }

int talk_open(net_kind_t kind, const char *host, int port)
{
    uint32_t start;
    int s;
    talk_wait();
    start = netcard_ms();
    while (!netcard_joined()) {
        if (!talk_wait()) { talk_fail("Stopped"); return -1; }
        if (passed(start, 30000)) { talk_fail("No network: %s", netcard_text()); return -1; }
    }
    /* one that is being closed may still have its place */
    while ((s = net_open(kind, host, port, ROOM)) < 0) {
        if (!talk_wait()) { talk_fail("Stopped"); return -1; }
        if (passed(start, 40000)) { talk_fail("The card has no connection left"); return -1; }
    }
    start = netcard_ms();
    for (;;) {
        const int state = net_state(s);
        if (state > 0) return s;
        if (state < 0) talk_fail("%.60s: %s", host, strstr(net_why(s), "DNS") ? "there is no such server" : strstr(net_why(s), "MEMORY") ? "the card has no memory for it" : "it does not answer");
        else if (!talk_wait()) talk_fail("Stopped");
        else if (passed(start, 45000)) talk_fail("%.60s: it does not answer", host);
        else continue;
        net_close(s);
        return -1;
    }
}

bool talk_send(int s, const void *p, size_t n)
{
    const uint8_t *b = p;
    const uint32_t start = netcard_ms();
    while (n) {
        const int k = net_send(s, b, n > 2048 ? 2048 : (int)n);
        if (k < 0) return talk_fail("The server hung up");
        b += k;
        n -= (size_t)k;
        if (!n) break;
        if (!talk_wait()) return talk_fail("Stopped");
        if (passed(start, 30000)) return talk_fail("The server takes nothing");
    }
    return true;
}

int talk_some(int s, void *p, size_t n, uint32_t ms)
{
    const uint32_t start = netcard_ms();
    for (;;) {
        const int k = net_recv(s, p, n > 65536 ? 65536 : (int)n);
        if (k > 0) return k;
        if (net_lost(s)) { talk_fail("Bytes were lost on the way"); return -1; }
        if (net_state(s) < 0) return 0;
        if (!talk_wait()) { talk_fail("Stopped"); return -1; }
        if (passed(start, ms)) { talk_fail("The server fell silent"); return -1; }
    }
}

bool talk_line(int s, char *line, size_t n, uint32_t ms)
{
    size_t k = 0;
    for (;;) {
        char c;
        const int r = talk_some(s, &c, 1, ms);
        if (r < 0) return false;
        if (!r) { line[k] = 0; return k ? true : talk_fail("The server hung up"); }
        if (c == '\n') break;
        if (k + 1 < n) line[k++] = c;
    }
    while (k && line[k - 1] == '\r') k--;
    line[k] = 0;
    return true;
}

bool heap_add(heap_t *h, const void *p, size_t n)
{
    if (h->n + n + 1 > h->room) {
        const size_t room = (h->n + n + 1) * 2 < 16384 ? 16384 : (h->n + n + 1) * 2;
        uint8_t *const q = disk_malloc(room);
        if (!q) return talk_fail("No memory for it");
        if (h->p) memcpy(q, h->p, h->n);
        free(h->p);
        h->p = q;
        h->room = room;
    }
    memcpy(h->p + h->n, p, n);
    h->n += n;
    h->p[h->n] = 0;
    return true;
}
