/*
 * frank-spectrum: ZiFi (see zifi.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The registers are after pico-speccy's ZiFi.cpp. The line has 115200 baud in the machine's own time: 230 bytes a frame.
 */
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "AtEmuCore.h"
#include "netcard.h"
#include "zifi.h"
extern "C" {
#include "disk.h"
}

enum { RX = 2048, TX = 256, BYTES = 230, ROOM = 256 * 1024 };

namespace {

struct Card : AtTransport {
    int      sock[AtEmuCore::MAX_LINKS];
    char     host[AtEmuCore::MAX_LINKS][48];
    uint16_t port[AtEmuCore::MAX_LINKS];
    char     name[33] = "";
    uint32_t time = 0;
    zifi_time_t date = {};

    Card() { for (int &s : sock) s = -1; }
    bool linkUp() override { return netcard_joined(); }
    bool ip(char *out, size_t n) override { if (!*netcard_address()) return false; snprintf(out, n, "%s", netcard_address()); return true; }
    bool mac(char *out, size_t n) override { snprintf(out, n, "00:00:00:00:00:00"); return true; }     /* the card does not say */
    const char *ssid() override { return name; }
    bool now(int &y, int &mo, int &d, int &h, int &mi, int &s) override {
        y = date.year; mo = date.month; d = date.day; h = date.hour; mi = date.minute; s = date.second;
        return y != 0;
    }
    uint32_t ms() override { return time; }
    bool open(int id, const char *h, uint16_t p, bool tls) override {
        close(id);
        snprintf(host[id], sizeof host[id], "%s", h);
        port[id] = p;
        sock[id] = net_open(tls ? NET_TLS : NET_TCP, h, p, ROOM);
        return sock[id] >= 0;
    }
    int  openState(int id) override { return net_state(sock[id]); }
    int  send(int id, const uint8_t *p, int n) override { return net_send(sock[id], p, n); }
    int  avail(int id) override { return net_there(sock[id]); }
    int  recv(int id, uint8_t *p, int n) override { return net_recv(sock[id], p, n); }
    bool closed(int id) override { return net_state(sock[id]) < 0; }
    void close(int id) override { net_close(sock[id]); sock[id] = -1; }
    bool remote(int id, char *out, size_t n, uint16_t &p) override { snprintf(out, n, "%s", host[id]); p = port[id]; return true; }
};

struct Zifi {
    Card      card;
    AtEmuCore esp;
    uint8_t   rx[RX], tx[TX];
    uint32_t  rx_in = 0, rx_out = 0, tx_in = 0, tx_out = 0;
    uint8_t   mode = 0, lcr = 0, ier = 0, mcr = 0, scr = 0, dll = 0, dlm = 0, uno = 0, last = 0;
    unsigned  went = 0, came = 0;
    Zifi() : esp(card) {}
};
Zifi *z;

int  take() { if (z->rx_in == z->rx_out) return -1; z->came++; return z->rx[z->rx_out++ % RX]; }
bool full() { return z->tx_in - z->tx_out >= TX - 1; }
void drain() { while (z->esp.canAccept() && z->tx_out != z->tx_in) z->esp.feed(z->tx[z->tx_out++ % TX]); }
void give(uint8_t v)
{
    if (full()) return;
    z->tx[z->tx_in++ % TX] = v;
    z->went++;
    if (z->tx_in - z->tx_out >= TX / 2) drain();
}

}

bool zifi_open(void)
{
    if (z) return true;
    void *const p = disk_malloc(sizeof(Zifi));
    if (!p) return false;
    z = new (p) Zifi();
    return true;
}

void zifi_close(void)
{
    if (!z) return;
    z->esp.reset(false);                    /* its connections go */
    z->~Zifi();
    free(z);
    z = nullptr;
}

void zifi_reset(void) { if (z) { zifi_close(); zifi_open(); } }

void zifi_tick(uint32_t ms, const char *network, const zifi_time_t *now)
{
    if (!z) return;
    z->card.time = ms;
    snprintf(z->card.name, sizeof z->card.name, "%s", network);
    if (now) z->card.date = *now; else z->card.date.year = 0;
    drain();
    z->esp.tick();
    int many = (int)(RX - (z->rx_in - z->rx_out));
    if (many > BYTES) many = BYTES;
    while (many) {
        uint8_t b[64];
        const int n = z->esp.produce(b, many < 64 ? many : 64);
        if (n <= 0) break;
        for (int i = 0; i < n; i++) z->rx[z->rx_in++ % RX] = b[i];
        many -= n;
    }
}

void zifi_out(uint16_t port, uint8_t v)
{
    const uint8_t hi = port >> 8;
    if (!z) return;
    if ((port & 0xFF) == 0x3B) {
        if (hi == 0xFC) z->uno = v;
        else if (z->uno == 0xC6) give(v);
    } else if (hi >= 0xF8) switch (hi & 7) {
        case 0: if (z->lcr & 0x80) z->dll = v; else give(v); break;
        case 1: (z->lcr & 0x80 ? z->dlm : z->ier) = v; break;
        case 3: z->lcr = v; break;
        case 4: z->mcr = v; break;
        case 7: z->scr = v; break;
        default: break;
    }
    else if (hi <= 0xBF) { if (z->mode == 1) give(v); }
    else if (hi == 0xC7) {
        if ((v & 0xF8) == 0xF0) z->mode = v & 7;
        else if (v <= 3) {
            if (v & 1) z->rx_out = z->rx_in;
            if (v & 2) z->tx_out = z->tx_in;
        }
    }
}

uint8_t zifi_in(uint16_t port)
{
    const uint8_t hi = port >> 8;
    int b;
    if (!z) return 0xFF;
    if ((port & 0xFF) == 0x3B) {
        if (hi == 0xFC) return z->uno;
        if (z->uno == 0xC6) { if ((b = take()) >= 0) z->last = (uint8_t)b; return z->last; }
        return z->uno == 0xC7 ? (uint8_t)((z->rx_in != z->rx_out ? 0x80 : 0) | (full() ? 0x40 : 0)) : 0xFF;
    }
    if (hi >= 0xF8) switch (hi & 7) {
        case 0: if (z->lcr & 0x80) return z->dll; b = take(); return b < 0 ? 0xFF : (uint8_t)b;
        case 1: return z->lcr & 0x80 ? z->dlm : z->ier;
        case 2: return 1;                                               /* no interrupt */
        case 3: return z->lcr;
        case 4: return z->mcr;
        case 5: return (uint8_t)((full() ? 0 : 0x60) | (z->rx_in != z->rx_out));
        case 6: return 0x30;
        default: return z->scr;
    }
    if (hi <= 0xBF) { b = take(); return b < 0 ? 0xFF : (uint8_t)b; }
    switch (hi) {
    case 0xC0: { const uint32_t n = z->rx_in - z->rx_out; return n > 255 ? 255 : (uint8_t)n; }
    case 0xC1: return (uint8_t)(z->tx_in - z->tx_out);
    case 0xC2: case 0xC3: case 0xC4: return 0;
    case 0xC7: return 0x10;                                             /* version 1.0 */
    default: return 0xFF;
    }
}

const char *zifi_text(void)
{
    static char t[80];
    if (!z) return "Off";
    snprintf(t, sizeof t, "%d connections, %u bytes out, %u in", z->esp.openLinks(), z->went, z->came);
    return t;
}
