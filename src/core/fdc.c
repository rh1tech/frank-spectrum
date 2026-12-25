/*
 * frank-spectrum: the Beta Disk interface, a WD1793 (KR1818VG93) and four drives
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Nothing runs by itself: a port access first does all that happened up to then,
 * a byte under the head at a time. A byte takes 32 us; that is also the grain of
 * the delays. The disks turn all the time.
 */
#include <string.h>
#include "disk.h"
#include "zx.h"

enum { BUSY = 0x01, INDEX = 0x02, DRQ = 0x02, TRACK0 = 0x04, LOST = 0x04, CRC = 0x08, NOT_FOUND = 0x10,
       LOADED = 0x20, DELETED = 0x20, PROTECTED = 0x40, NOT_READY = 0x80 };
enum { IDLE, STEP, VERIFY, FIND_ID, READ_ID, FIND_DATA, READ_DATA, READ_CRC, WRITE_GAP, WRITE_DATA, READ_TRACK, WRITE_TRACK };
enum { SETTLE = 469 };                      /* 15 ms */

static struct {
    uint8_t command, status, track, sector, data, system;
    bool drq, intrq, type1, loaded;
    int  drive, side, dir;
    uint8_t head[DISK_DRIVES];

    int64_t n;                              /* bytes since the machine began, done */
    int  state, wait;
    int  revs, marks, count, size;
    uint8_t id[6];
    uint16_t crc;
    bool turning;                           /* a whole-track command has seen the index */
    int  crc_out;                           /* F7: the second byte is still to be written, or -1 */
} f;

void *fdc_memory(size_t *size) { *size = sizeof f; return &f; }

static disk_t *drive(void) { return &disk[f.drive]; }

static int track_index(void) { return f.head[f.drive] * 2 + f.side; }

static uint16_t crc16(uint16_t crc, uint8_t v)
{
    crc ^= (uint16_t)(v << 8);
    for (int i = 0; i < 8; i++) crc = (uint16_t)(crc << 1 ^ (crc & 0x8000 ? 0x1021 : 0));
    return crc;
}

static void end(void)
{
    f.status &= (uint8_t)~BUSY;
    f.intrq = true;
    f.state = IDLE;
}

/* the disk gives a byte, the CPU has 32 us to take it */
static void give(uint8_t v)
{
    if (f.drq) f.status |= LOST;
    f.data = v;
    f.drq = true;
}

/* and the other way round */
static uint8_t take(bool more)
{
    uint8_t v = f.data;
    if (f.drq) {
        f.status |= LOST;
        v = 0;
    }
    f.drq = more;
    return v;
}

static void put(int at, uint8_t v, bool mark)
{
    disk_t *const d = drive();
    disk_track_t *const t = &d->track[track_index()];
    t->byte[at] = v;
    if (mark) t->mark[at >> 3] |= (uint8_t)(1 << (at & 7));
    else t->mark[at >> 3] &= (uint8_t)~(1 << (at & 7));
    d->changed = true;
    disk_writes++;
    d->dirty[track_index() >> 3] |= (uint8_t)(1 << (track_index() & 7));
}

static void move(int dir)
{
    uint8_t *const h = &f.head[f.drive];
    if (dir > 0 && *h < DISK_CYLS - 1) ++*h;
    if (dir < 0 && *h) --*h;
}

static void look_for_id(void)
{
    f.state = FIND_ID;
    f.revs = f.marks = 0;
}

/* type I: one step, or the end of them */
static void step(void)
{
    static const uint16_t rate[4] = { 188, 375, 625, 938 };     /* 6, 12, 20, 30 ms at 1 MHz */
    const uint8_t what = f.command >> 4;

    if (what < 2) {                         /* RESTORE, SEEK */
        if (what == 0 && !f.head[f.drive]) f.track = f.data = 0;
        if (f.track == f.data) {
            f.state = VERIFY;
            return;
        }
        f.dir = f.data > f.track ? 1 : -1;
        f.track = (uint8_t)(f.track + f.dir);
        if (f.dir < 0 && !f.head[f.drive]) f.track = 0;
        move(f.dir);
    } else {
        if (what & 1) f.track = (uint8_t)(f.track + f.dir);
        if (f.dir < 0 && !f.head[f.drive]) f.track = 0;
        move(f.dir);
        f.state = VERIFY;
    }
    f.wait = rate[f.command & 3];
}

static void found_id(void)
{
    const bool good = !f.crc;

    if (f.type1) {
        if (f.id[0] == f.track && good) {
            f.status &= (uint8_t)~CRC;
            end();
            return;
        }
        if (f.id[0] == f.track) f.status |= CRC;
    } else if ((f.command & 0xF0) == 0xC0) {
        f.sector = f.id[0];
        if (!good) f.status |= CRC;
        end();
        return;
    } else if (f.id[0] == f.track && f.id[2] == f.sector && (!(f.command & 2) || (f.id[1] & 1) == (f.command >> 3 & 1))) {
        if (good) {
            f.status &= (uint8_t)~CRC;
            f.size = 128 << (f.id[3] & 3);
            f.state = f.command & 0x20 ? WRITE_GAP : FIND_DATA;
            f.count = 0;
            f.marks = 0;
            return;
        }
        f.status |= CRC;
    }
    f.state = FIND_ID;
    f.marks = 0;
}

static void sector_done(void)
{
    if (f.command & 0x10) {
        f.sector++;
        look_for_id();
    } else end();
}

/* a sector's data field, from its zeros to the byte behind the CRC */
static void write_data(int at)
{
    const int i = f.count++;

    if (i < 12) put(at, 0, false);
    else if (i < 15) put(at, 0xA1, true);
    else if (i == 15) {
        const uint8_t v = f.command & 1 ? 0xF8 : 0xFB;
        put(at, v, false);
        f.crc = crc16(0xCDB4, v);
    } else if (i < 16 + f.size) {
        const uint8_t v = take(i < 15 + f.size);
        put(at, v, false);
        f.crc = crc16(f.crc, v);
    } else if (i < 18 + f.size) put(at, (uint8_t)(i == 16 + f.size ? f.crc >> 8 : f.crc), false);
    else {
        put(at, 0xFF, false);
        sector_done();
    }
}

static void write_track(int at)
{
    uint8_t v;

    if (f.crc_out >= 0) {
        put(at, (uint8_t)f.crc_out, false);
        f.crc_out = -1;
        return;
    }
    v = take(true);
    if (v == 0xF5 || v == 0xF6) {
        if (v == 0xF5 && !f.marks++) f.crc = 0xFFFF;
        v = v == 0xF5 ? 0xA1 : 0xC2;
        put(at, v, true);
        f.crc = crc16(f.crc, v);
        return;
    }
    f.marks = 0;
    if (v == 0xF7) {
        f.crc_out = f.crc & 0xFF;
        put(at, (uint8_t)(f.crc >> 8), false);
        return;
    }
    put(at, v, false);
    f.crc = crc16(f.crc, v);
}

/* the byte that has just gone by under the head */
static void pass(void)
{
    const disk_t *const d = drive();
    const int track = track_index();
    int at;
    uint8_t v;
    bool mark;

    if (f.wait) {
        f.wait--;
        return;
    }
    if (f.state == STEP) {
        step();
        return;
    }
    if (f.state == VERIFY) {
        if (f.command & 4) {
            f.wait = SETTLE;
            look_for_id();
        } else end();
        return;
    }
    if (!d->track) {
        /* there are no index pulses to count to five either; TR-DOS gives up by itself */
        return;
    }
    at = (int)(f.n % d->len[track]);
    v = d->track[track].byte[at];
    mark = d->track[track].mark[at >> 3] >> (at & 7) & 1;
    switch (f.state) {
    case FIND_ID:
        if (!at && ++f.revs > 5) {
            f.status |= NOT_FOUND;
            end();
        } else if (mark) f.marks++;
        else {
            if (f.marks && v == 0xFE) {
                f.crc = crc16(0xCDB4, v);
                f.count = 0;
                f.state = READ_ID;
            }
            f.marks = 0;
        }
        break;
    case READ_ID:
        if (!at) f.revs++;
        f.id[f.count] = v;
        f.crc = crc16(f.crc, v);
        if (!f.type1 && (f.command & 0xF0) == 0xC0) give(v);
        if (++f.count == 6) found_id();
        break;
    case FIND_DATA:
        if (mark) f.marks++;
        else if (f.marks && (v & 0xFC) == 0xF8) {
            if (!(v & 2)) f.status |= DELETED;
            else f.status &= (uint8_t)~DELETED;
            f.crc = crc16(0xCDB4, v);
            f.count = f.size;
            f.state = READ_DATA;
            break;
        } else f.marks = 0;
        if (++f.count > 43) {
            f.state = FIND_ID;
            f.marks = 0;
        }
        break;
    case READ_DATA:
        f.crc = crc16(f.crc, v);
        give(v);
        if (!--f.count) f.state = READ_CRC;
        break;
    case READ_CRC:
        f.crc = crc16(f.crc, v);
        if (++f.count < 2) break;
        if (f.crc) {
            f.status |= CRC;
            end();
        } else sector_done();
        break;
    case WRITE_GAP:
        if (++f.count == 2) f.drq = true;
        if (f.count == 11 && f.drq) {
            f.status |= LOST;
            f.drq = false;
            end();
        }
        if (f.count == 22) {
            f.count = 0;
            f.state = WRITE_DATA;
        }
        break;
    case WRITE_DATA:
        write_data(at);
        break;
    case READ_TRACK:
        if (!at) {
            if (f.turning) {
                end();
                break;
            }
            f.turning = true;
        }
        if (f.turning) give(v);
        break;
    case WRITE_TRACK:
        if (!at) {
            if (f.turning || f.drq) {
                if (!f.turning) f.status |= LOST;       /* the first byte did not come in time */
                f.drq = false;
                end();
                break;
            }
            f.turning = true;
        }
        if (f.turning) write_track(at);
        break;
    default: break;
    }
}

/* all that has happened before T-state t of this frame */
static void catch_up(int t)
{
    const int64_t time = (int64_t)zx.frames * zx.frame_t + t;
    const int64_t n = time * 31250 / zx.model->cpu_hz;
    for (; f.n < n && f.state != IDLE; f.n++) pass();
    f.n = n;
}

static void command(uint8_t v)
{
    if ((v & 0xF0) == 0xD0) {
        if (f.state != IDLE) {
            f.state = IDLE;
            f.status &= (uint8_t)~BUSY;
        } else {
            f.type1 = true;
            f.status = 0;
        }
        f.drq = false;
        f.intrq = v & 8;
        return;
    }
    if (f.state != IDLE) return;
    f.command = v;
    f.status = BUSY;
    f.drq = f.intrq = false;
    f.wait = 0;
    f.type1 = !(v & 0x80);
    if (f.type1) {
        f.loaded = v & 8;
        f.state = STEP;
        if (v < 0x10) {
            f.track = 0xFF;
            f.data = 0;
        }
        if (v >= 0x40) f.dir = v & 0x20 ? -1 : 1;
        return;
    }
    f.loaded = true;
    if (!drive()->track) {
        end();
        return;
    }
    if (((v & 0xE0) == 0xA0 || (v & 0xF0) == 0xF0) && drive()->protect) {
        f.status |= PROTECTED;
        end();
        return;
    }
    f.wait = v & 4 ? SETTLE : 0;
    f.turning = false;
    f.crc_out = -1;
    if (v < 0xE0) look_for_id();
    else if (v & 0x10) {
        f.state = WRITE_TRACK;
        f.marks = 0;
        f.drq = true;
    } else f.state = READ_TRACK;
}

static uint8_t status(void)
{
    const disk_t *const d = drive();
    uint8_t v = f.status;

    f.intrq = false;
    if (!d->track) v |= NOT_READY;
    if (!f.type1) return (uint8_t)(v | (f.drq ? DRQ : 0));
    if (d->track && f.n % d->len[track_index()] < 125) v |= INDEX;      /* 4 ms */
    if (!f.head[f.drive]) v |= TRACK0;
    if (f.loaded) v |= LOADED;
    if (d->protect) v |= PROTECTED;
    return v;
}

uint8_t fdc_in(int t, uint8_t port)
{
    catch_up(t);
    if (port & 0x80) return (uint8_t)((f.intrq ? 0x80 : 0) | (f.drq ? 0x40 : 0) | 0x3F);
    switch (port >> 5) {
    case 0: return status();
    case 1: return f.track;
    case 2: return f.sector;
    default:
        f.drq = false;
        return f.data;
    }
}

void fdc_out(int t, uint8_t port, uint8_t v)
{
    catch_up(t);
    if (port & 0x80) {
        const bool was = f.system & 4;
        f.system = v;
        f.drive = v & 3;
        f.side = !(v & 0x10);
        if (!(v & 4)) {                     /* held in reset */
            f.state = IDLE;
            f.status = 0;
            f.type1 = true;
            f.drq = f.intrq = false;
        } else if (!was) command(0x03);     /* which the chip does by itself when let go */
        return;
    }
    if (!(f.system & 4)) return;
    switch (port >> 5) {
    case 0: command(v); break;
    case 1: f.track = v; break;
    case 2: f.sector = v; break;
    default:
        f.data = v;
        f.drq = false;
        break;
    }
}

void fdc_reset(void)
{
    uint8_t head[DISK_DRIVES];
    memcpy(head, f.head, sizeof head);
    memset(&f, 0, sizeof f);
    memcpy(f.head, head, sizeof head);      /* the machine's reset does not move them */
    f.type1 = true;
    f.dir = 1;
    f.sector = 1;
}

bool fdc_busy(void) { return f.state != IDLE; }
