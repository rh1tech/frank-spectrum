/*
 * frank-spectrum: a FRANK Netcard (see netcard.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A command ends with CR alone: the card starts on it at once, and an LF that comes after "AT+SSEND" would be the
 * first byte of the data. One command at a time; what sockets receive comes between the answers.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "netcard.h"

enum { OFF, PROBE, QUIET1, QUIET2, FASTER, STAT, JOIN, REST, OPEN, CLOSE, PROMPT, SENDING, SCAN, RESET, WAIT };
enum { S_FREE, S_WANTED, S_OPENING, S_OPEN, S_OVER };
enum { LINE = 512, TX = 4096, SLOW = 115200, FAST = 921600 };

typedef struct {
    uint8_t state, kind;
    bool at_card, leave, lost, again;       /* the card has it; it is to be closed; bytes were lost; it was tried twice */
    uint16_t port;
    char host[128], why[40];
    uint8_t *rx, *tx;
    uint32_t size, rx_in, rx_out, tx_in, tx_out;
} sock_t;

static struct {
    netcard_config_t c;
    void (*write)(const void *, size_t);
    void (*baud)(uint32_t);
    int state, tries, at, next, sending;    /* at: the socket that the command is about */
    uint32_t now, until, rate;
    char in[LINE], text[96], ip[20];
    int in_n, data, data_at, held;          /* data: bytes of a datagram still to come; held: its place in rx */
    bool joined, long_line, fast;
    int scan;                               /* 0 none, 1 wanted, 2 running, 3 done, 4 failed */
    netcard_found_t found[NETCARD_FOUND];
    int founds;
    sock_t s[NETCARD_SOCKETS];
} *n;

static void say(const char *s) { snprintf(n->text, sizeof n->text, "%s", s); }

static void to(int state, const char *command, uint32_t ms)
{
    n->state = state;
    n->until = n->now + ms;
    if (command) { n->write(command, strlen(command)); n->write("\r", 1); }
}
static void later(uint32_t ms) { to(WAIT, NULL, ms); }
static void probe(void) { n->write("\r", 1); to(PROBE, "AT", 700); }        /* the CR ends what noise there was */

static void over(sock_t *s)
{
    s->at_card = false;
    if (s->leave) { free(s->rx); free(s->tx); memset(s, 0, sizeof *s); }
    else if (s->state) s->state = S_OVER;
}
static void left(void)                      /* the network, or all that the card knew */
{
    n->joined = false;
    n->ip[0] = 0;
    for (int i = 0; i < NETCARD_SOCKETS; i++) if (n->s[i].state != S_WANTED) over(&n->s[i]);
}

/* ---- the sockets' wishes, one after the other ---- */

static uint32_t unsent(const sock_t *s) { return s->tx_in - s->tx_out; }

static uint32_t wanted(void) { return n->fast ? FAST : SLOW; }

static void work(void)
{
    char t[190];
    if (n->baud && n->rate != wanted()) { snprintf(t, sizeof t, "AT+BAUD=%d", (int)wanted()); to(FASTER, t, 1000); return; }
    if (n->scan == 1) { n->scan = 2; n->founds = 0; to(SCAN, "AT+WSCAN", 15000); return; }
    for (int k = 0; k < NETCARD_SOCKETS; k++) {
        const int i = (n->next + k) % NETCARD_SOCKETS;
        sock_t *const s = &n->s[i];
        if (!s->state) continue;
        if (s->state == S_WANTED && s->leave) { over(s); continue; }
        n->at = i;
        if (s->state == S_WANTED) {
            static const char *const kinds[] = { "TCP", "TLS", "UDP" };
            if (!n->joined) continue;
            snprintf(t, sizeof t, "AT+SOPEN=%d,%s,%s,%d", i, kinds[s->kind], s->host, s->port);
            s->state = S_OPENING;
            to(OPEN, t, 30000);
        } else if (s->at_card && unsent(s) && s->state == S_OPEN) {
            uint32_t many = unsent(s);
            if (s->kind == NET_UDP) { many = s->tx[s->tx_out % TX]; many |= (uint32_t)s->tx[(s->tx_out + 1) % TX] << 8; }
            else if (many > 1024) many = 1024;
            n->sending = (int)many;
            snprintf(t, sizeof t, "AT+SSEND=%d,%d", i, n->sending);
            to(PROMPT, t, 5000);
        } else if (s->leave) {
            if (!s->at_card) { over(s); continue; }
            snprintf(t, sizeof t, "AT+SCLOSE=%d", i);
            to(CLOSE, t, 5000);
        } else continue;
        n->next = (i + 1) % NETCARD_SOCKETS;
        return;
    }
}

static void put_data(sock_t *s)             /* the card waits for exactly so many */
{
    uint32_t from = s->tx_out + (s->kind == NET_UDP ? 2 : 0);
    for (int left = n->sending; left; ) {
        const uint32_t at = from % TX;
        const int k = left < (int)(TX - at) ? left : (int)(TX - at);
        n->write(s->tx + at, (size_t)k);
        from += (uint32_t)k;
        left -= k;
    }
    s->tx_out = from;
}

/* ---- what the card says ---- */

static void found(char *s)                  /* NAME,DBM,KIND,CHANNEL; a name may have commas */
{
    char *f[3];
    int i, dbm;
    for (int k = 2; k >= 0; k--) { if (!(f[k] = strrchr(s, ','))) return; *f[k]++ = 0; }
    if (!*s) return;                        /* it hides */
    dbm = atoi(f[0]);
    for (i = 0; i < n->founds && strcmp(n->found[i].name, s); i++) { }
    if (i < n->founds) {
        if (n->found[i].dbm >= dbm) return;
        memmove(&n->found[i], &n->found[i + 1], (size_t)(--n->founds - i) * sizeof n->found[0]);
    }
    for (i = n->founds; i > 0 && n->found[i - 1].dbm < dbm; i--) { }
    if (i == NETCARD_FOUND) return;
    if (n->founds == NETCARD_FOUND) n->founds--;
    memmove(&n->found[i + 1], &n->found[i], (size_t)(n->founds++ - i) * sizeof n->found[0]);
    snprintf(n->found[i].name, sizeof n->found[i].name, "%s", s);
    n->found[i].dbm = dbm;
    n->found[i].open = atoi(f[1]) == 7;
}

static bool others(int but) { for (int i = 0; i < NETCARD_SOCKETS; i++) if (i != but && n->s[i].at_card) return true; return false; }
static bool closing(int but) { for (int i = 0; i < NETCARD_SOCKETS; i++) if (i != but && n->s[i].at_card && n->s[i].leave) return true; return false; }
static void rest(void) { to(REST, NULL, 0); }
static void joined(const char *ip)
{
    n->joined = true;
    if (ip) { snprintf(n->ip, sizeof n->ip, "%.19s", ip); n->ip[strcspn(n->ip, ",")] = 0; }
    snprintf(n->text, sizeof n->text, "On %s", n->c.name);
    rest();
}

static void answer(char *s)
{
    char t[160];
    const bool ok = !strcmp(s, "OK"), error = !strncmp(s, "ERROR", 5);
    sock_t *const about = &n->s[n->at];
    if (!strcmp(s, "+READY")) { left(); if (n->state != PROBE) probe(); return; }       /* it was reset */
    if (!strcmp(s, "+WDISCONN")) { left(); say("The network is lost"); later(3000); return; }
    if (!strncmp(s, "+SCLOSED:", 9)) {
        const int i = atoi(s + 9);
        if (i >= 0 && i < NETCARD_SOCKETS && n->s[i].at_card) {
            over(&n->s[i]);
            if ((n->state == PROMPT || n->state == SENDING || n->state == CLOSE) && n->at == i) n->until = n->now + 1500;
        }
        return;
    }
    switch (n->state) {
    case PROBE:
        if (error) probe();                 /* noise before it: but it is there */
        if (!ok) break;
        n->tries = 0;
        to(STAT, "AT+WSTAT", 3000);
        break;
    case FASTER:
        if (ok) { n->baud(n->rate = wanted()); later(200); }                    /* the card changes 50 ms after its OK; then it is asked again */
        if (error) to(STAT, "AT+WSTAT", 3000);
        break;
    case STAT:
        if (!strncmp(s, "+WSTAT:", 7)) {
            const size_t k = strlen(n->c.name);
            const bool there = k && !strncmp(s + 7, "CONNECTED,", 10) && !strncmp(s + 17, n->c.name, k) && s[17 + k] == ',';
            if (!there) left();
            else { joined(s + 18 + k); n->state = STAT; }
        }
        if (!ok && !error) break;
        if (n->scan == 1 || n->joined) { rest(); break; }
        if (!n->c.name[0]) { say("No network is chosen"); rest(); break; }
        snprintf(n->text, sizeof n->text, "Joining %s", n->c.name);
        snprintf(t, sizeof t, "AT+WJOIN=%s,%s", n->c.name, n->c.password);
        to(JOIN, t, 25000);
        break;
    case SCAN:
        if (!strncmp(s, "+WSCAN:", 7)) found(s + 7);
        if (ok || error) { n->scan = ok ? 3 : 4; to(STAT, "AT+WSTAT", 3000); }
        break;
    case JOIN:
        if (!strncmp(s, "+WJOIN:", 7)) snprintf(n->ip, sizeof n->ip, "%.19s", s + 7), n->ip[strcspn(n->ip, ",")] = 0;
        if (ok) joined(NULL);
        if (!error) break;
        if (strstr(s, "PASSWORD")) snprintf(n->text, sizeof n->text, "%s: wrong password", n->c.name);
        else if (strstr(s, "SSID")) snprintf(n->text, sizeof n->text, "%s is not on the air", n->c.name);
        else snprintf(n->text, sizeof n->text, "%s does not let it in", n->c.name);
        later(15000);
        break;
    case OPEN:
        if (!ok && !error) break;
        if (ok) { about->at_card = true; about->state = S_OPEN; }
        else if (strstr(s, "ALREADY_OPEN")) {                               /* from before a restart */
            about->state = S_WANTED;
            snprintf(t, sizeof t, "AT+SCLOSE=%d", n->at);
            to(CLOSE, t, 5000);
            break;
        } else if (strstr(s, "LOW_MEMORY") && closing(n->at)) {             /* first those that are on their way out */
            about->state = S_WANTED;
            later(50);
            break;
        } else if (strstr(s, "LOW_MEMORY") && !about->again && !others(n->at)) {
            /* it gives back what connections took only in part: after some twenty of them TLS needs a card that starts anew */
            about->again = true;
            about->state = S_WANTED;
            say("The card starts anew");
            to(RESET, "AT+RST", 2000);
            break;
        } else { snprintf(about->why, sizeof about->why, "%.39s", s + (s[5] == ':' ? 6 : 0)); over(about); }
        rest();
        break;
    case RESET: if (ok) { left(); if (n->baud) n->baud(n->rate = SLOW); later(3000); } break;       /* its +READY comes before that */
    case CLOSE: if (ok || error) { if (about->state != S_WANTED) over(about); rest(); } break;
    case PROMPT:
        if (*s == '>') { put_data(about); to(SENDING, NULL, 15000); }
        if (error) { over(about); rest(); }
        break;
    case SENDING:
        if (!strcmp(s, "SEND OK")) rest();
        else if (!strcmp(s, "SEND FAIL") || error) { if (about->kind != NET_UDP) about->tx_out = about->tx_in; rest(); }
        break;
    default: break;
    }
}

/* ---- the line ---- */

static void header(int at, int bytes)
{
    sock_t *const s = at >= 0 && at < NETCARD_SOCKETS ? &n->s[at] : NULL;
    n->data = bytes;
    n->data_at = -1;
    if (!s || !s->at_card || !s->rx || s->leave) return;
    if (s->size - (s->rx_in - s->rx_out) < (uint32_t)bytes + 2) {
        s->lost = true;
        if (s->kind != NET_UDP) s->leave = false, s->state = S_OVER;       /* what has a hole is worth nothing */
        return;
    }
    if (s->state != S_OPEN) return;
    n->data_at = at;
    n->held = 0;
}

static void data(uint8_t b)
{
    n->data--;
    if (n->data_at < 0) return;
    sock_t *const s = &n->s[n->data_at];
    if (!s->rx) return;
    if (s->kind == NET_UDP) {               /* its length first; it counts when it is whole */
        if (!n->held) {
            const int k = n->data + 1;
            s->rx[s->rx_in % s->size] = (uint8_t)k;
            s->rx[(s->rx_in + 1) % s->size] = (uint8_t)(k >> 8);
            n->held = 2;
        }
        s->rx[(s->rx_in + (uint32_t)n->held++) % s->size] = b;
        if (!n->data) s->rx_in += (uint32_t)n->held;
    } else s->rx[s->rx_in++ % s->size] = b;
}

void netcard_bytes(const uint8_t *p, size_t k)
{
    if (!n || n->state == OFF) return;
    while (k--) {
        const char c = (char)*p++;
        if (n->data) { data((uint8_t)c); continue; }
        if (c == '\n' || c == '\r') {
            /* CR and LF end the header of a datagram; its data come after both */
            if (c == '\r' && n->in_n && !strncmp(n->in, "+SRECV:", 7)) continue;
            n->in[n->in_n] = 0;
            if (n->in_n && !n->long_line) {
                int at, bytes;
                if (sscanf(n->in, "+SRECV:%d,%d", &at, &bytes) == 2 && bytes > 0 && bytes <= 4096) header(at, bytes);
                else answer(n->in);
            }
            n->in_n = 0;
            n->in[0] = 0;
            n->long_line = false;
        } else if (n->in_n < LINE - 1) { n->in[n->in_n++] = c; n->in[n->in_n] = 0; }
        else n->long_line = true;
    }
}

void netcard_tick(uint32_t ms)
{
    if (!n) return;
    n->now = ms;
    if (n->state == OFF) return;
    if (n->state == REST) { work(); return; }
    if (n->state == WAIT && n->scan == 1) { probe(); return; }
    if ((int32_t)(ms - n->until) < 0) return;
    if (n->state != WAIT) { n->data = n->in_n = 0; n->in[0] = 0; }
    switch (n->state) {
    case PROBE:
        n->tries++;
        if (n->baud) n->baud(n->rate = n->rate == SLOW ? FAST : SLOW);      /* it may be at the other speed since before */
        if (n->tries % 4) { probe(); break; }
        say("No answer from the card");
        left();
        if (n->scan == 1 || n->scan == 2) n->scan = 4;
        to(QUIET1, NULL, 1200);             /* still in PPP mode from other firmware? the way out of it: */
        break;
    case QUIET1: n->write("+++", 3); to(QUIET2, NULL, 1200); break;
    case QUIET2: n->write("\r", 1); probe(); break;
    case SCAN: n->scan = 4; probe(); break;
    case OPEN: case PROMPT: case SENDING: over(&n->s[n->at]); probe(); break;
    default: probe(); break;                /* it fell silent */
    }
}

void netcard_start(const netcard_config_t *c, void (*write)(const void *, size_t), void (*baud)(uint32_t))
{
    const uint32_t now = n ? n->now : 0;
    if (n) netcard_stop();
    else if (!(n = disk_malloc(sizeof *n))) return;     /* what is in it is not zero after power-on */
    memset(n, 0, sizeof *n);
    n->c = *c;
    n->write = write;
    n->baud = baud;
    n->rate = SLOW;
    n->now = now;
    say("Looking for the card");
    later(0);
}

void netcard_stop(void)
{
    if (!n) return;
    for (int i = 0; i < NETCARD_SOCKETS; i++) { n->s[i].leave = true; over(&n->s[i]); }
    if (n->baud && n->rate != SLOW && n->state != OFF && n->state > QUIET2) {
        char t[32];                         /* whoever comes next expects it there */
        snprintf(t, sizeof t, "AT+BAUD=%d\r", SLOW);
        n->write(t, strlen(t));
    }
    n->state = OFF;
    n->scan = 0;
    n->joined = false;
    say("Off");
}

void netcard_fast(bool on) { if (n) n->fast = on; }
uint32_t netcard_ms(void) { return n ? n->now : 0; }
bool netcard_joined(void) { return n && n->state != OFF && n->joined; }
const char *netcard_address(void) { return n ? n->ip : ""; }
void netcard_scan(void) { if (n && n->state != OFF) { n->scan = 1; n->founds = 0; } }
int netcard_scanned(const netcard_found_t **list)
{
    if (list) *list = n ? n->found : NULL;
    return !n || n->state == OFF || n->scan == 4 ? -2 : n->scan == 3 ? n->founds : -1;
}
const char *netcard_text(void) { return n ? n->text : "Off"; }

/* ---- sockets ---- */

static sock_t *sock(int i) { return n && i >= 0 && i < NETCARD_SOCKETS && n->s[i].state && !n->s[i].leave ? &n->s[i] : NULL; }

int net_open(net_kind_t kind, const char *host, int port, size_t room)
{
    if (!n || n->state == OFF || strlen(host) >= sizeof n->s[0].host || strpbrk(host, ",\r\n") || port < 1 || port > 65535) return -1;
    for (int i = 0; i < NETCARD_SOCKETS; i++) {
        sock_t *const s = &n->s[i];
        if (s->state) continue;
        s->rx = disk_malloc(room);
        s->tx = disk_malloc(TX);
        if (!s->rx || !s->tx) { free(s->rx); free(s->tx); s->rx = s->tx = NULL; return -1; }
        s->size = (uint32_t)room;
        s->kind = (uint8_t)kind;
        s->port = (uint16_t)port;
        snprintf(s->host, sizeof s->host, "%s", host);
        s->state = S_WANTED;
        return i;
    }
    return -1;
}

int net_state(int i) { const sock_t *const s = sock(i); return !s || s->state == S_OVER ? -1 : s->state == S_OPEN; }
int net_unsent(int i) { const sock_t *const s = sock(i); return s ? (int)unsent(s) : 0; }
const char *net_why(int i) { const sock_t *const s = sock(i); return s ? s->why : ""; }
bool net_lost(int i) { const sock_t *const s = sock(i); return s && s->lost; }
void net_close(int i) { sock_t *const s = sock(i); if (s) { s->leave = true; if (!s->at_card && s->state != S_OPENING) over(s); } }

int net_send(int i, const void *p, int k)
{
    sock_t *const s = sock(i);
    const uint8_t *b = p;
    if (!s || s->state == S_OVER) return -1;
    const uint32_t room = TX - unsent(s);
    if (s->kind == NET_UDP) {
        if (k < 1 || k > 1024 || (uint32_t)k + 2 > room) return 0;
        s->tx[s->tx_in++ % TX] = (uint8_t)k;
        s->tx[s->tx_in++ % TX] = (uint8_t)(k >> 8);
    } else if ((uint32_t)k > room) k = (int)room;
    for (int j = 0; j < k; j++) s->tx[s->tx_in++ % TX] = b[j];
    return k;
}

int net_there(int i)
{
    const sock_t *const s = sock(i);
    if (!s || s->rx_in == s->rx_out) return 0;
    return s->kind == NET_UDP ? s->rx[s->rx_out % s->size] | s->rx[(s->rx_out + 1) % s->size] << 8 : (int)(s->rx_in - s->rx_out);
}

int net_recv(int i, void *p, int k)
{
    sock_t *const s = sock(i);
    uint8_t *b = p;
    const int there = net_there(i);
    if (k > there) k = there;
    if (!s || k <= 0) return 0;
    uint32_t from = s->rx_out + (s->kind == NET_UDP ? 2 : 0);
    for (int j = 0; j < k; j++) b[j] = s->rx[from++ % s->size];
    s->rx_out = s->kind == NET_UDP ? s->rx_out + 2 + (uint32_t)there : from;
    return k;
}
