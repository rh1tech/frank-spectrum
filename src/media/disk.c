/*
 * frank-spectrum: disk images made into tracks
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * MFM at 250 kbit/s and 300 turns a minute: 6250 bytes a track. The controller
 * (core/fdc.c) reads and writes these, so it needs to know nothing of files.
 */
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "disk.h"

disk_t disk[DISK_DRIVES];
uint32_t disk_writes;
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
void *(*disk_malloc)(size_t) = malloc;
#else                                       /* as the board's PSRAM after power-on: not zero, so the tests find who counts on it */
static void *filled(size_t n) { void *const p = malloc(n); if (p) memset(p, 0xAA, n); return p; }
void *(*disk_malloc)(size_t) = filled;
#endif

/* ---- writing a track --------------------------------------------------------- */

static disk_track_t *to;
static int at;
static uint16_t crc;

static void byte(uint8_t v)
{
    if (at < DISK_ROOM) to->byte[at++] = v;
    crc ^= (uint16_t)(v << 8);
    for (int i = 0; i < 8; i++) crc = (uint16_t)(crc << 1 ^ (crc & 0x8000 ? 0x1021 : 0));
}

static void fill(int n, uint8_t v) { while (n-- > 0) byte(v); }

static void address_mark(uint8_t v)
{
    fill(12, 0);
    crc = 0xFFFF;
    for (int i = 0; i < 3; i++) {
        to->mark[at >> 3] |= (uint8_t)(1 << (at & 7));
        byte(0xA1);
    }
    byte(v);
}

static void write_crc(bool good)
{
    const uint16_t c = good ? crc : (uint16_t)~crc;
    byte((uint8_t)(c >> 8));
    byte((uint8_t)c);
}

/* gap3: what follows each sector. data NULL: an address with nothing behind it */
static void sector(const uint8_t id[4], const uint8_t *data, int size, bool deleted, bool good, int gap3)
{
    address_mark(0xFE);
    for (int i = 0; i < 4; i++) byte(id[i]);
    write_crc(true);
    fill(22, 0x4E);
    if (!data) return;
    address_mark(deleted ? 0xF8 : 0xFB);
    for (int i = 0; i < size; i++) byte(data[i]);
    write_crc(good);
    fill(gap3, 0x4E);
}

static void start(disk_track_t *t)
{
    to = t;
    at = 0;
    memset(t, 0, sizeof *t);
    memset(t->byte, 0x4E, sizeof t->byte);
}

static int finish(void) { return at > DISK_LEN ? at : DISK_LEN; }

/* ---- drives ---------------------------------------------------------------------- */

void disk_eject(int drive)
{
    free(disk[drive].track);
    memset(&disk[drive], 0, sizeof disk[drive]);
}

bool disk_blank(int drive)
{
    disk_t *const d = &disk[drive];
    disk_eject(drive);
    d->track = disk_malloc(DISK_CYLS * 2 * sizeof *d->track);
    if (!d->track) return false;
    d->cyls = DISK_CYLS;
    d->sides = 2;
    for (int i = 0; i < DISK_CYLS * 2; i++) {
        start(&d->track[i]);
        d->len[i] = DISK_LEN;
    }
    return true;
}

/* ---- the formats ------------------------------------------------------------------- */

/* 16 sectors of 256 bytes, in the order TR-DOS formats them */
static void trdos_track(disk_track_t *t, int cyl, const uint8_t *data, size_t left)
{
    static const uint8_t none[256];
    start(t);
    fill(10, 0x4E);
    for (int i = 0; i < 16; i++) {
        const int n = i / 2 + (i & 1) * 8;
        const uint8_t id[4] = { (uint8_t)cyl, 0, (uint8_t)(n + 1), 1 };
        uint8_t part[256];
        const uint8_t *from = none;
        if (left >= (size_t)n * 256 + 256) from = data + n * 256;
        else if (left > (size_t)n * 256) {
            memset(part, 0, sizeof part);
            memcpy(part, data + n * 256, left - (size_t)n * 256);
            from = part;
        }
        sector(id, from, 256, false, true, 60);
    }
}

static bool trd(disk_t *d, const uint8_t *data, size_t size)
{
    int sides = 2;
    if (size < 9 * 256 || size > (size_t)DISK_CYLS * 2 * 4096) return false;
    if (data[0x8E7] == 0x10 && (data[0x8E3] == 0x18 || data[0x8E3] == 0x19)) sides = 1;
    d->sides = (uint8_t)sides;
    for (int i = 0; i < DISK_CYLS * 2 / (3 - sides); i++) {
        const size_t from = (size_t)i * 4096;
        const int track = sides == 2 ? i : i * 2;
        /* past the file's end it is a formatted disk all the same, up to cylinder 79 */
        if (from >= size && track >= 160) break;
        trdos_track(&d->track[track], track / 2, from < size ? data + from : data, from < size ? size - from : 0);
    }
    return true;
}

/* an archive of files: put on an empty TR-DOS disk */
static bool scl(disk_t *d, const uint8_t *data, size_t size)
{
    const int files = size > 9 ? data[8] : 0;
    const uint8_t *body = data + 9 + files * 14;
    uint8_t track[4096];
    int sectors = 0, next = 16, track_n = 1;
    size_t left;

    if (size < 9 + (size_t)files * 14 || files > 128) return false;
    memset(track, 0, sizeof track);
    for (int i = 0; i < files; i++) {
        uint8_t *const e = track + i * 16;
        memcpy(e, data + 9 + i * 14, 14);
        e[14] = (uint8_t)(next & 15);
        e[15] = (uint8_t)(next >> 4);
        next += e[13];
        sectors += e[13];
    }
    if (next > 2560 || size < (size_t)(body - data) + (size_t)sectors * 256) return false;
    track[0x8E1] = (uint8_t)(next & 15);
    track[0x8E2] = (uint8_t)(next >> 4);
    track[0x8E3] = 0x16;                    /* 80 cylinders, 2 sides */
    track[0x8E4] = (uint8_t)files;
    track[0x8E5] = (uint8_t)(2560 - next);
    track[0x8E6] = (uint8_t)((2560 - next) >> 8);
    track[0x8E7] = 0x10;
    memset(track + 0x8EA, ' ', 9);
    memcpy(track + 0x8F5, "SCL     ", 8);
    trdos_track(&d->track[0], 0, track, sizeof track);
    for (left = (size_t)sectors * 256; track_n < 160; track_n++) {
        const size_t n = left < 4096 ? left : 4096;
        trdos_track(&d->track[track_n], track_n / 2, body, n);
        body += n;
        left -= n;
    }
    return true;
}

static unsigned le16(const uint8_t *p) { return p[0] | (unsigned)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | (uint32_t)le16(p + 2) << 16; }

/* any sectors: what they are called, their size, whether their CRC was right */
static bool fdi(disk_t *d, const uint8_t *data, size_t size)
{
    const uint8_t *h = data + 14;
    unsigned cyls, heads;
    uint32_t body;

    if (size < 14) return false;
    cyls = le16(data + 4);
    heads = le16(data + 6);
    body = le16(data + 10);
    h += le16(data + 12);
    if (!cyls || cyls > DISK_CYLS || heads < 1 || heads > 2) return false;
    d->protect = data[3];
    for (unsigned i = 0; i < cyls * heads; i++) {
        disk_track_t *const t = &d->track[i / heads * 2 + i % heads];
        uint32_t from, bytes = 0;
        int n, gap;
        if (h + 7 > data + size || h + 7 + h[6] * 7 > data + size) return false;
        from = body + le32(h);
        n = h[6];
        for (int j = 0; j < n; j++) bytes += h[7 + j * 7 + 4] & 0x40 ? 0 : 128u << (h[7 + j * 7 + 3] & 7);
        start(t);
        gap = n ? (DISK_LEN - 20 - (int)bytes) / n - 62 : 0;    /* 62: marks, gap 2 and CRCs of one */
        if (gap > 80) gap = 80;
        if (gap < 1) gap = 1;
        fill(10, 0x4E);
        for (int j = 0; j < n; j++) {
            const uint8_t *const s = h + 7 + j * 7;
            const int bytes_n = 128 << (s[3] & 7);
            const uint32_t where = from + le16(s + 5);
            const bool none = s[4] & 0x40;
            if (!none && (where > size || (uint32_t)bytes_n > size - where)) return false;
            sector(s, none ? NULL : data + where, bytes_n, s[4] & 0x80, s[4] >> (s[3] & 7) & 1, gap);
        }
        d->len[i / heads * 2 + i % heads] = (uint16_t)finish();
        h += 7 + n * 7;
    }
    return true;
}

/* the tracks themselves */
static bool udi(disk_t *d, const uint8_t *data, size_t size)
{
    const uint8_t *p = data + 16;
    unsigned cyls, sides;

    if (size < 20) return false;
    cyls = data[9] + 1u;
    sides = data[10] + 1u;
    p += le32(data + 12);
    if (cyls > DISK_CYLS || sides > 2) return false;
    for (unsigned i = 0; i < cyls * sides; i++) {
        disk_track_t *const t = &d->track[i / sides * 2 + i % sides];
        unsigned len;
        if (p < data || p + 3 > data + size) return false;
        len = le16(p + 1);
        if (p[0] != 0 || p + 3 + len + (len + 7) / 8 > data + size) return false;
        if (len) {
            const unsigned kept = len < DISK_ROOM ? len : DISK_ROOM;
            memcpy(t->byte, p + 3, kept);
            memcpy(t->mark, p + 3 + len, (kept + 7) / 8);
            d->len[i / sides * 2 + i % sides] = (uint16_t)kept;
        }
        p += 3 + len + (len + 7) / 8;
    }
    return true;
}

bool disk_insert(int drive, const char *name, const uint8_t *data, size_t size)
{
    const char *const dot = strrchr(name, '.');
    disk_t *const d = &disk[drive];
    bool ok = false;

    if (!disk_blank(drive)) return false;
    if (size > 9 && !memcmp(data, "SINCLAIR", 8)) ok = scl(d, data, size);
    else if (size > 14 && !memcmp(data, "FDI", 3)) ok = fdi(d, data, size);
    else if (size > 16 && !memcmp(data, "UDI!", 4)) ok = udi(d, data, size);
    else if (dot && !strcasecmp(dot, ".trd")) ok = trd(d, data, size);
    if (!ok) disk_eject(drive);
    return ok;
}

/* ---- back into files --------------------------------------------------------------------- */

static uint16_t crc_of(const uint8_t *p, int n)
{
    uint16_t c = 0xCDB4;                    /* of the three A1 before it */
    while (n--) {
        c ^= (uint16_t)(*p++ << 8);
        for (int i = 0; i < 8; i++) c = (uint16_t)(c << 1 ^ (c & 0x8000 ? 0x1021 : 0));
    }
    return c;
}

/* the byte after the next three marked A1 from `from` on, or -1 */
static int next_mark(const disk_track_t *t, int len, int from)
{
    for (int i = from, run = 0; i < len; i++) {
        const bool a1 = t->byte[i] == 0xA1 && t->mark[i >> 3] >> (i & 7) & 1;
        if (!a1 && run >= 3) return i;
        run = a1 ? run + 1 : 0;
    }
    return -1;
}

bool disk_trd_track(const disk_t *d, int track, uint8_t out[4096])
{
    const disk_track_t *const t = &d->track[track];
    const int len = d->len[track];
    unsigned found = 0;

    for (int i = next_mark(t, len, 0); i >= 0; i = next_mark(t, len, i)) {
        const uint8_t *const id = t->byte + i;
        int j;
        if (id[0] != 0xFE) continue;        /* data without an address: what is left of an old format */
        if (i + 7 > len || crc_of(id, 5) != (id[5] << 8 | id[6])) return false;
        if (id[3] < 1 || id[3] > 16 || id[4] != 1 || id[1] != track / 2 || found >> (id[3] - 1) & 1) return false;
        j = next_mark(t, len, i + 7);
        if (j < 0 || j > i + 60 || j + 259 > len || t->byte[j] != 0xFB) return false;
        if (crc_of(t->byte + j, 257) != (t->byte[j + 257] << 8 | t->byte[j + 258])) return false;
        memcpy(out + (id[3] - 1) * 256, t->byte + j + 1, 256);
        found |= 1u << (id[3] - 1);
        i = j + 259;
        if (i >= len) break;
    }
    return found == 0xFFFF;
}

static bool blank(const disk_t *d, int track) { return next_mark(&d->track[track], d->len[track], 0) < 0; }

int disk_trd_tracks(const disk_t *d)
{
    uint8_t data[4096];
    const int step = 3 - d->sides;
    int n = 0;

    if (!d->track || !disk_trd_track(d, 0, data)) return 0;
    for (int i = 0; i < DISK_CYLS * 2 / step; i++) {
        if (disk_trd_track(d, i * step, data)) n = i + 1;
        else if (!blank(d, i * step)) return 0;
    }
    return n < 160 / step ? 160 / step : n;
}

/* 80 cylinders, or as many as have something on them */
static int udi_cyls(const disk_t *d)
{
    int n = DISK_CYLS;
    while (n > 80 && blank(d, n * 2 - 1) && blank(d, n * 2 - 2)) n--;
    return n;
}

size_t disk_udi_size(const disk_t *d)
{
    size_t n = 16 + 4;
    for (int i = 0; i < udi_cyls(d) * 2; i++) n += 3u + d->len[i] + (d->len[i] + 7u) / 8;
    return n;
}

/* UDI's CRC, as its description has it (sinclair.wiki.zxnet.co.uk): a CRC-32 with a signed shift */
static uint32_t udi_crc(int32_t c, const uint8_t *p, size_t n)
{
    while (n--) {
        c ^= -1 ^ *p++;
        for (int k = 8; k--;) {
            const int32_t low = -(c & 1);
            c >>= 1;
            c ^= (int32_t)(0xEDB88320u & (uint32_t)low);
        }
        c ^= -1;
    }
    return (uint32_t)c;
}

bool disk_udi(const disk_t *d, bool (*put)(const void *data, size_t n))
{
    const uint32_t whole = (uint32_t)disk_udi_size(d) - 4;
    const int cyls = udi_cyls(d);
    uint8_t head[16] = { 'U', 'D', 'I', '!', (uint8_t)whole, (uint8_t)(whole >> 8), (uint8_t)(whole >> 16),
                         (uint8_t)(whole >> 24), 0, (uint8_t)(cyls - 1), 1, 0, 0, 0, 0, 0 };
    uint32_t c = udi_crc(-1, head, sizeof head);
    uint8_t end[4];

    if (!put(head, sizeof head)) return false;
    for (int i = 0; i < cyls * 2; i++) {
        const uint8_t h[3] = { 0, (uint8_t)d->len[i], (uint8_t)(d->len[i] >> 8) };
        const size_t marks = (d->len[i] + 7u) / 8;
        c = udi_crc((int32_t)c, h, 3);
        c = udi_crc((int32_t)c, d->track[i].byte, d->len[i]);
        c = udi_crc((int32_t)c, d->track[i].mark, marks);
        if (!put(h, 3) || !put(d->track[i].byte, d->len[i]) || !put(d->track[i].mark, marks)) return false;
    }
    for (int i = 0; i < 4; i++) end[i] = (uint8_t)(c >> i * 8);
    return put(end, 4);
}

void disk_saved(disk_t *d)
{
    d->changed = false;
    memset(d->dirty, 0, sizeof d->dirty);
}
