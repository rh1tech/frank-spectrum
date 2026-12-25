/*
 * frank-spectrum: Sinclair's network (see zxnet.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * After the Interface 1's own ROM. A 0 written to #F7 makes the line active, and an active line reads as 1.
 *   the scout: active, the sender's number in 8 bits of 190 T-states, rest;
 *   a packet: active for 80 T-states, then for each byte a rest, 8 bits from the lowest, active: 40 each; rest.
 * A header has 8 bytes: to (0: everybody), from, the number (2), type, length, the data's sum, the header's.
 * It is answered by a packet of one byte, 1, unless it is for everybody; then come the data, and an answer again.
 * Who receives writes to #EF before each byte: the hardware then stops the CPU until its first bit.
 */
#include <stdio.h>
#include <string.h>
#include "disk.h"
#include "zx.h"
#include "zxnet.h"

enum { IDLE, SCOUT, HEAD, ANSWER1, BODY, ANSWER2,           /* the machine sends */
       CALL, GIVE_HEAD, TAKE1, GIVE_BODY, TAKE2 };          /* it receives */
enum { QUEUE = 4, LONG = 120, REFUSALS = 8, KEEP = 250 /* frames without a word */, AGAIN = 40 };
typedef struct { uint16_t n; uint8_t b[8 + 256]; } packet_t;
typedef struct { packet_t p[QUEUE]; uint8_t first, count; } queue_t;

static struct {
    uint8_t state, own;                 /* own: the machine makes the line active */
    uint32_t out_t, in_t;
    int outs;                           /* of a scout or of a byte */
    int need, got;                      /* bytes of the packet that it sends */
    uint8_t byte;
    packet_t pack;
    const uint8_t *give;                /* what it is given; NULL: nothing */
    int left, bit;                      /* bytes; bits of this one, 0: it has not asked for them */
    int polls, refused;
    bool peer;
} n;
static queue_t *out, *in;
static const uint8_t yes = 1;

static bool memory(void)
{
    if (!out && (out = disk_malloc(2 * sizeof *out))) { memset(out, 0, 2 * sizeof *out); in = out + 1; }
    return out;
}
static packet_t *front(queue_t *q) { return &q->p[q->first]; }
static void drop(queue_t *q) { if (q->count) { q->first = (q->first + 1) % QUEUE; q->count--; } }
static bool push(queue_t *q, const packet_t *p)
{
    if (q->count == QUEUE) return false;
    q->p[(q->first + q->count++) % QUEUE] = *p;
    return true;
}

void zxnet_reset(void) { const bool peer = n.peer; memset(&n, 0, sizeof n); n.peer = peer; }

static uint8_t sum(const uint8_t *p, int k) { uint8_t s = 0; while (k--) s = (uint8_t)(s + *p++); return s; }

static void give(const uint8_t *p, int bytes, int state) { n.give = p; n.left = bytes; n.bit = 0; n.polls = 0; n.state = (uint8_t)state; }
static void take(int bytes, int state) { n.need = bytes; n.got = 0; n.outs = -1; n.polls = 0; n.state = (uint8_t)state; }

static void sent(void)
{
    n.state = IDLE;
    n.pack.n = (uint16_t)(8 + n.pack.b[5]);
    if (n.peer && memory()) push(out, &n.pack);
}

static void received(void) { drop(in); n.refused = 0; n.state = IDLE; }

/* it has sent all bytes that were expected */
static void taken(void)
{
    const uint8_t *const b = n.pack.b;
    switch (n.state) {
    case HEAD:
        n.state = IDLE;
        if (sum(b, 7) != b[7]) break;
        if (!b[0]) { if (b[5]) take(b[5], BODY); else sent(); }
        /* nobody there, or not so fast: no answer, and it tries again */
        else if (n.peer && memory() && out->count < QUEUE) give(&yes, 1, ANSWER1);
        break;
    case BODY:
        if (b[0]) give(&yes, 1, ANSWER2);
        else sent();
        break;
    case TAKE1:
        if (n.byte != 1) n.state = IDLE;
        else if (front(in)->b[5]) give(front(in)->b + 8, front(in)->b[5], GIVE_BODY);
        else received();
        break;
    case TAKE2: if (n.byte == 1) received(); else n.state = IDLE; break;
    default: break;
    }
}

/* it has been given all */
static void given(void)
{
    n.give = NULL;
    switch (n.state) {
    case ANSWER1: if (n.pack.b[5]) take(n.pack.b[5], BODY); else sent(); break;
    case ANSWER2: sent(); break;
    case GIVE_HEAD:
        if (front(in)->b[0]) take(1, TAKE1);
        else if (front(in)->b[5]) give(front(in)->b + 8, front(in)->b[5], GIVE_BODY);
        else received();
        break;
    case GIVE_BODY: if (front(in)->b[0]) take(1, TAKE2); else received(); break;
    default: n.state = IDLE; break;
    }
}

/* the program has gone away, or does not want it */
static void refuse(void)
{
    n.give = NULL;
    n.state = IDLE;
    n.polls = 0;
    if (++n.refused >= REFUSALS) received();        /* it is for somebody else */
}

void zxnet_out(uint32_t t, uint8_t v)
{
    const uint32_t dt = t - n.out_t;
    const bool taking = n.state == HEAD || n.state == BODY || n.state == TAKE1 || n.state == TAKE2;
    n.out_t = t;
    n.own = !(v & 1);
    if (dt > 100000 && n.state != IDLE && t - n.in_t > 100000) { n.give = NULL; n.state = IDLE; }
    if (n.state == SCOUT && dt < 1000) {
        if (++n.outs == 10) take(8, HEAD);
        return;
    }
    if (!taking || (n.outs == 0 && !n.got && dt > LONG)) {      /* a leader that was longer is a scout's */
        if (taking) { n.state = SCOUT; n.outs = 2; return; }
        if (n.own) { n.give = NULL; n.state = SCOUT; n.outs = 1; }
        return;
    }
    if (n.outs < 0) { if (n.own) n.outs = 0; return; }
    if (n.got == n.need) { taken(); return; }                   /* the rest after the last one */
    if (n.outs >= 1 && n.outs <= 8) n.byte = (uint8_t)(n.byte >> 1 | n.own << 7);
    if (++n.outs < 10) return;
    n.outs = 0;
    if (n.state == HEAD) n.pack.b[n.got] = n.byte;
    else if (n.state == BODY) n.pack.b[8 + n.got] = n.byte;
    n.got++;
}

void zxnet_control(uint8_t v) { if (n.give && !(v & 0x20)) n.bit = 8; }

uint8_t zxnet_in(uint32_t t)
{
    const uint32_t dt = t - n.in_t;
    n.in_t = t;
    if (n.state == CALL) {
        if (dt > 1000) give(front(in)->b, 8, GIVE_HEAD);        /* it has seen the scout and let it pass */
        else if (++n.polls > 200) refuse();
        return 1;
    }
    if (n.give) {
        uint8_t v;
        if (!n.bit) {                                           /* it looks for the leader */
            if (++n.polls > 8) refuse();
            return 1;
        }
        n.polls = 0;
        v = *n.give >> (8 - n.bit) & 1;
        if (!--n.bit) { n.give++; if (!--n.left) given(); }
        return v;
    }
    /* A program that sends looks whether the line is at rest every 54 T-states; one that waits for a call, every 98. */
    if ((n.state == TAKE1 || n.state == TAKE2) && dt < 70 && ++n.polls > 20) refuse();
    if (n.state != IDLE || n.own || !in || !in->count) return n.own;
    if (dt < 75 || dt > 250) { n.polls = 0; return 0; }
    if (++n.polls < 4) return 0;
    n.polls = 0;
    n.state = CALL;
    return 1;
}

/* ---- the line ----
 * H: I am here. Pnn and hex: a packet, and which one. Ann: it is here. One at a time, and again until it is answered. */

static struct { uint8_t seq, last; bool any, waits; uint32_t heard, hello, when; unsigned sent, got; } l;

static uint8_t answers[4], answer_n;

bool zxnet_there(uint32_t frame) { return l.any && frame - l.heard < KEEP; }

void zxnet_tick(uint32_t frame, bool (*send)(const char *line))
{
    static char *s;
    if (!s && !(s = disk_malloc(ZXNET_LINE))) return;
    n.peer = zxnet_there(frame);
    while (answer_n) {
        snprintf(s, ZXNET_LINE, "A%02X", answers[0]);
        if (!send(s)) return;
        memmove(answers, answers + 1, --answer_n);
    }
    if (frame - l.hello >= 50) { if (send("H")) l.hello = frame; }
    if (!out || !out->count) return;
    if (!n.peer) { drop(out); l.waits = false; return; }
    if (l.waits && frame - l.when < AGAIN) return;
    {
        const packet_t *const p = front(out);
        int k = snprintf(s, ZXNET_LINE, "P%02X", l.seq);
        for (int i = 0; i < p->n; i++) k += snprintf(s + k, ZXNET_LINE - (size_t)k, "%02X", p->b[i]);
    }
    if (send(s)) { l.waits = true; l.when = frame; }
}

static int hex(const char *s)
{
    int v = 0;
    for (int i = 0; i < 2; i++) {
        const char c = s[i];
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v << 4 | d;
    }
    return v;
}

void zxnet_line(uint32_t frame, const char *s)
{
    static packet_t *into;
    const char c = *s;
    int seq;
    if (c != 'H' && c != 'P' && c != 'A') return;
    if (c != 'H' && (seq = hex(s + 1)) < 0) return;
    if (!memory() || (!into && !(into = disk_malloc(sizeof *into)))) return;
    l.any = true;
    l.heard = frame;
    if (c == 'H') return;
    if (c == 'A') {
        if (l.waits && seq == l.seq) { drop(out); l.waits = false; l.seq = l.seq == 255 ? 1 : l.seq + 1; l.sent++; }
        return;
    }
#define p (*into)
    for (p.n = 0, s += 3; *s && p.n < sizeof p.b; s += 2) { const int v = hex(s); if (v < 0) return; p.b[p.n++] = (uint8_t)v; }
    if (*s || p.n < 8 || p.n != 8 + p.b[5] || sum(p.b, 7) != p.b[7] || sum(p.b + 8, p.b[5]) != p.b[6]) return;
    if (seq != l.last || !l.got) {
        if (!push(in, &p)) return;                              /* it comes again */
        l.last = (uint8_t)seq;
        l.got++;
    }
#undef p
    if (answer_n < sizeof answers) answers[answer_n++] = (uint8_t)seq;
}

void zxnet_text(char *to, size_t size, uint32_t frame)
{
    snprintf(to, size, "%s, %u packets sent, %u here, %d wait to go, %d to be read, state %d", zxnet_there(frame) ? "somebody is there" : "nobody is there",
             l.sent, l.got, out ? out->count : 0, in ? in->count : 0, n.state);
}
