/*
 * frank-spectrum: what a file is (see zxinfo.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Every offset comes from a file, so every one is looked at before it is used: in()
 * says whether n bytes at an offset are there.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "tapefile.h"
#include "inflate.h"
#include "rzx.h"
#include "zxinfo.h"

static zxinfo_t *to;
static const uint8_t *file, *letters;
static size_t have, size;

static bool in(size_t at, size_t n) { return at <= have && n <= have - at; }

zxf_kind_t zxinfo_kind(const char *name)
{
    static const struct { const char *end; zxf_kind_t kind; } ends[] = {
        { ".sna", ZXF_SNA }, { ".z80", ZXF_Z80 }, { ".szx", ZXF_SZX }, { ".tap", ZXF_TAP }, { ".tzx", ZXF_TAP }, { ".cdt", ZXF_TAP }, { ".pzx", ZXF_TAP }, { ".csw", ZXF_TAP }, { ".trd", ZXF_TRD }, { ".scl", ZXF_SCL },
        { ".fdi", ZXF_FDI }, { ".udi", ZXF_UDI }, { ".dsk", ZXF_DSK }, { ".dck", ZXF_DCK }, { ".ay", ZXF_AY }, { ".pok", ZXF_POK }, { ".rzx", ZXF_RZX }, { ".rom", ZXF_ROM }, { ".mdr", ZXF_MDR } };
    const char *const dot = strrchr(name, '.');
    if (dot) for (unsigned i = 0; i < sizeof ends / sizeof ends[0]; i++) if (!strcasecmp(dot, ends[i].end)) return ends[i].kind;
    return ZXF_OTHER;
}

bool zxinfo_is_disk(zxf_kind_t k) { return k >= ZXF_TRD && k <= ZXF_DSK; }

/* ---- letters on the screen ----------------------------------------------------------- */

static void clear(uint8_t attribute, uint8_t border)
{
    memset(to->screen, 0, 6144);
    memset(to->screen + 6144, attribute, 768);
    to->border = border;
}

static void print(int row, int col, const char *s, int n, int ink)
{
    for (; n-- > 0 && *s && col < 32; s++, col++) {
        const unsigned c = (uint8_t)*s;
        const uint8_t *const g = letters + (c < 32 || c > 127 ? 0 : c - 32) * 8;
        if (row < 0 || row > 23) return;
        for (int i = 0; i < 8; i++) to->screen[(row & 24) << 8 | i << 8 | (row & 7) << 5 | col] = g[i];
        if (ink >= 0) to->screen[6144 + row * 32 + col] = (uint8_t)(0x40 | ink);
    }
}

/* a name out of a file, for a C string: letters only, no spaces behind it */
static void name_of(char *out, const uint8_t *from, int n)
{
    int i;
    for (i = 0; i < n; i++) out[i] = from[i] >= 32 && from[i] < 127 ? (char)from[i] : ' ';
    while (i && out[i - 1] == ' ') i--;
    out[i] = 0;
}

/* ---- snapshots ------------------------------------------------------------------------- */

static void sna(void)
{
    size_t at = 27;
    const bool big = size > 49179;
    snprintf(to->what, sizeof to->what, "Snapshot, %s", big ? "128K" : "48K");
    if (!in(0, 27 + 6912)) return;
    if (big && in(49181, 1) && file[49181] & 8) {   /* it shows bank 7 */
        const int paged = file[49181] & 7;
        if (paged == 7) at = 27 + 32768;
        else {
            at = 49183;
            for (int b = 0; b < 7; b++) if (b != 5 && b != 2 && b != paged) at += 16384;
        }
        if (!in(at, 6912)) at = 27;
    }
    memcpy(to->screen, file + at, 6912);
    to->border = file[26] & 7;
}

/* ED ED n v: v n times */
static void unpack(size_t at, size_t n, bool packed)
{
    size_t out = 0;
    const size_t end = in(at, n) ? at + n : have;
    if (!packed) { if (in(at, 6912)) memcpy(to->screen, file + at, 6912); return; }
    while (at < end && out < 6912) {
        if (at + 4 <= end && file[at] == 0xED && file[at + 1] == 0xED) {
            for (int i = file[at + 2]; i && out < 6912; i--) to->screen[out++] = file[at + 3];
            at += 4;
        } else to->screen[out++] = file[at++];
    }
}

static void z80(void)
{
    static const char *const hw[] = { [0] = "48K", [1] = "48K", [3] = "48K", [4] = "128K", [5] = "128K", [6] = "128K", [7] = "+3",
        [9] = "Pentagon", [10] = "Scorpion", [12] = "+2", [13] = "+2A", [14] = "TC2048", [15] = "TC2068" };
    int flags, shown = 8;
    size_t at;

    snprintf(to->what, sizeof to->what, "Snapshot");
    if (!in(0, 30)) return;
    flags = file[12] == 255 ? 1 : file[12];
    to->border = flags >> 1 & 7;
    if (le16(file + 6)) {
        snprintf(to->what, sizeof to->what, "Snapshot, 48K");
        unpack(30, have > 30 ? have - 30 : 0, flags & 0x20);
        return;
    }
    if (!in(30, 6)) return;
    {
        const unsigned extra = le16(file + 30), m = file[34];
        const bool v2 = extra == 23;
        const char *name = m < sizeof hw / sizeof hw[0] ? hw[m] : NULL;
        if (v2 && m == 3) name = "128K";
        if (name) snprintf(to->what, sizeof to->what, "Snapshot, %s", name);
        if (name && strcmp(name, "48K") && strncmp(name, "TC", 2) && file[35] & 8) shown = 10;
        at = 32 + extra;
    }
    while (in(at, 3)) {
        const unsigned n = le16(file + at);
        const size_t body = n == 0xFFFF ? 16384 : n;
        if (file[at + 2] == shown) { unpack(at + 3, body, n != 0xFFFF); return; }
        at += 3 + body;
    }
}

/* ---- tapes ----------------------------------------------------------------------------- */

static void szx(void)
{
    static const char *const hw[] = { "16K", "48K", "128K", "+2", "+2A", "+3", "+3e", "Pentagon", "TC2048", "TC2068", "Scorpion", "SE",
                                      "TS2068", "Pentagon 512", "Pentagon 1024", "48K", "128Ke" };
    const uint8_t *page5 = NULL, *page7 = NULL, *b;
    size_t at = 8, n5 = 0, n7 = 0;
    bool seven = false;

    snprintf(to->what, sizeof to->what, "Snapshot");
    if (!in(0, 8) || memcmp(file, "ZXST", 4)) return;
    if (file[6] < sizeof hw / sizeof hw[0]) snprintf(to->what, sizeof to->what, "Snapshot, %s", hw[file[6]]);
    while (in(at, 8)) {
        const size_t n = le32(file + at + 4);
        b = file + at;
        if (!in(at + 8, n)) break;
        if (!memcmp(b, "SPCR", 4) && n >= 2) { to->border = b[8] & 7; seven = b[9] & 8 && file[6] >= 2 && file[6] != 8 && file[6] != 9; }
        if (!memcmp(b, "RAMP", 4) && n > 3) {
            if (b[10] == 5) page5 = b + 8, n5 = n;
            if (b[10] == 7) page7 = b + 8, n7 = n;
        }
        at += 8 + n;
    }
    if (seven && page7) page5 = page7, n5 = n7;
    if (!page5) return;
    if (page5[0] & 1) inflate_zlib(to->screen, 6912, page5 + 3, n5 - 3);        /* it stops when that is full */
    else if (n5 >= 3 + 6912) memcpy(to->screen, page5 + 3, 6912);
}

static void tap(void)
{
    static const char *const types[4] = { "Program", "Numbers", "Letters", "Bytes" };
    static const char *const whats[] = { "Tape", "Tape", "Tape, TZX", "Tape, PZX", "Tape, a recording" };
    const int format = tapefile_format(file, have);
    int blocks = 0, row = 2;
    bool picture = false, headed = false;
    size_t at = tapefile_first(format), n;

    clear(0x07, 0);
    for (; format && (n = tapefile_next(format, file, have, at)); at += n) {
        tape_block_t b;
        char name[11], text[48];
        if (!tapefile_describe(format, file + at, n, &b)) continue;
        blocks++;
        if (b.length == 19 && b.bytes[0] == 0 && b.bytes[1] < 4) {
            name_of(name, b.bytes + 2, 10);
            if (!to->title[0]) snprintf(to->title, sizeof to->title, "%s", name);
            snprintf(text, sizeof text, "%-8s%-10s%6u", types[b.bytes[1]], name, le16(b.bytes + 12));
            if (!picture && row < 23) print(row++, 1, text, 31, b.bytes[1] == 3 ? 5 : b.bytes[1] ? 4 : 6);
            headed = true;
            continue;
        }
        if (b.length == 6914 && !picture) {
            memcpy(to->screen, b.bytes + 1, 6912);
            picture = true;
        }
        /* one without a header of its own */
        if (!picture && row < 23 && !(headed && b.bytes)) {
            if (b.bytes) snprintf(text, sizeof text, "%-18s%6u", "...", (unsigned)(b.length > 1 ? b.length - 2 : 0));
            else snprintf(text, sizeof text, "%s", b.text);
            print(row++, 1, text, 31, b.bytes ? 7 : 3);
        }
        if (b.bytes) headed = false;
    }
    if (!picture) print(0, 1, to->title[0] ? to->title : "A tape", 30, 7);
    snprintf(to->what, sizeof to->what, "%s", whats[format]);
    snprintf(to->detail, sizeof to->detail, "%d%s block%s", blocks, have < size ? "+" : "", blocks == 1 ? "" : "s");
}

/* ---- TR-DOS disks -------------------------------------------------------------------------- */

/* the catalogue: entries of `step` bytes, a name of 8, the type, its sectors at 13 */
static void catalogue(const uint8_t *e, int files, int step, const char *label, int total_free)
{
    int n = 0, shown = 0;
    clear(0x07, 0);
    print(0, 0, label[0] ? label : "TR-DOS disk", 32, 7);
    for (int i = 0; i < files; i++, e += step) {
        char name[9], text[20];
        if (e[0] == 0) break;
        if (e[0] == 1) continue;                    /* deleted */
        n++;
        if (e[8] == 'B' && to->programs >= 0) {
            if (!memcmp(e, "boot    ", 8)) to->programs = -1;
            else if (!to->programs++) memcpy(to->run, e, 8);
        }
        if (shown == 40) continue;
        name_of(name, e, 8);
        snprintf(text, sizeof text, "%-8s%c%c%c%3d", name, e[8] == 'B' ? '<' : ' ', e[8] >= 32 && e[8] < 127 ? e[8] : '?',
                 e[8] == 'B' ? '>' : ' ', e[13]);
        print(2 + shown / 2, shown & 1 ? 17 : 0, text, 15, e[8] == 'B' ? 6 : e[8] == 'C' ? 5 : 4);
        shown++;
    }
    if (n > shown) {
        char more[24];
        snprintf(more, sizeof more, "and %d more", n - shown);
        print(23, 0, more, 32, 7);
    }
    snprintf(to->title, sizeof to->title, "%s", label);
    if (total_free >= 0) snprintf(to->detail, sizeof to->detail, "%d files, %d KB free", n, total_free / 4);
    else snprintf(to->detail, sizeof to->detail, "%d files", n);
}

/* sector n (1 to 16) of cylinder 0, side 0: in the format of the file */
static const uint8_t *trdos_sector(zxf_kind_t k, int n)
{
    if (k == ZXF_TRD) return in((size_t)(n - 1) * 256, 256) ? file + (n - 1) * 256 : NULL;
    if (k == ZXF_FDI) {
        size_t h;
        if (!in(0, 14)) return NULL;
        h = 14 + le16(file + 12);
        if (!in(h, 7) || !in(h + 7, file[h + 6] * 7u)) return NULL;
        for (int i = 0; i < file[h + 6]; i++) {
            const uint8_t *const s = file + h + 7 + i * 7;
            const size_t at = (size_t)le16(file + 10) + le32(file + h) + le16(s + 5);
            if (s[2] == n && s[3] == 1) return in(at, 256) ? file + at : NULL;
        }
    }
    if (k == ZXF_UDI && in(0, 19)) {        /* the bytes under the head: an address, then its data */
        const size_t t = 16 + le32(file + 12) + 3, len = in(t - 3, 3) ? le16(file + t - 2) : 0;
        if (t > size || !in(t, len)) return NULL;
        for (size_t i = t; i + 8 < t + len; i++) {
            if (memcmp(file + i, "\xA1\xA1\xA1\xFE", 4) || file[i + 6] != n || file[i + 7] != 1) continue;
            for (size_t j = i + 10; j < i + 60 && j + 260 <= t + len; j++)
                if (!memcmp(file + j, "\xA1\xA1\xA1", 3) && (file[j + 3] == 0xFB || file[j + 3] == 0xF8)) return file + j + 4;
        }
    }
    return NULL;
}

static void trdos(zxf_kind_t k)
{
    const uint8_t *const info = trdos_sector(k, 9);
    uint8_t list[8 * 256];
    char label[12];

    snprintf(to->what, sizeof to->what, "Beta disk");
    if (!info || info[0xE7] != 0x10) {
        clear(0x07, 0);
        print(0, 0, "Not a TR-DOS disk", 32, 7);
        return;
    }
    memset(list, 0, sizeof list);
    for (int i = 0; i < 8; i++) {
        const uint8_t *const s = trdos_sector(k, i + 1);
        if (!s) break;
        memcpy(list + i * 256, s, 256);
    }
    name_of(label, info + 0xF5, 8);
    catalogue(list, 128, 16, label, (int)le16(info + 0xE5));
}

static void scl(void)
{
    snprintf(to->what, sizeof to->what, "Beta disk, files");
    clear(0x07, 0);
    if (in(0, 9) && !memcmp(file, "SINCLAIR", 8) && in(9, file[8] * 14u)) catalogue(file + 9, file[8], 14, "", -1);
}

/* ---- +3 disks ------------------------------------------------------------------------------- */

/* where in the file track n of side 0 is */
static size_t dsk_track(int n)
{
    const bool extended = !memcmp(file, "EXTENDED", 8);
    size_t at = 256;
    for (int i = 0; i < n * file[0x31]; i++) at += extended ? (i < 204 ? file[0x34 + i] * 256u : 0) : le16(file + 0x32);
    return at;
}

static const uint8_t *dsk_sector(size_t track, int index, int *id, unsigned *bytes)
{
    size_t at = track + 256;
    if (!in(track, 256) || memcmp(file + track, "Track", 5) || index >= file[track + 0x15] || index > 28) return NULL;
    for (int i = 0;; i++) {
        const uint8_t *const s = file + track + 0x18 + i * 8;
        const unsigned stored = le16(s + 6), n = !memcmp(file, "EXTENDED", 8) && stored ? stored : 128u << (s[3] & 7);
        if (i == index) {
            *id = s[2];
            *bytes = n;
            return in(at, n) ? file + at : NULL;
        }
        at += n;
    }
}

static void dsk(void)
{
    int first = 255, id, reserved = 1, files = 0, row = 0;
    unsigned n;
    const uint8_t *boot = NULL, *s;
    uint8_t list[2048];
    size_t track;
    unsigned got = 0;

    snprintf(to->what, sizeof to->what, "+3 disk");
    clear(0x07, 0);
    if (!in(0, 256) || (memcmp(file, "MV - CPC", 8) && memcmp(file, "EXTENDED", 8))) return;
    snprintf(to->detail, sizeof to->detail, "%d tracks, %d side%s", file[0x30], file[0x31], file[0x31] == 1 ? "" : "s");
    if (file[0x31] < 1 || file[0x31] > 2) return;
    track = dsk_track(0);
    for (int i = 0; i < 29; i++) if ((s = dsk_sector(track, i, &id, &n)) && id < first) { first = id; boot = s; }
    if (first == 0x41) reserved = 2;                /* a CPC's system disk, and its data disk */
    else if (first == 0xC1) reserved = 0;
    else if (boot && boot[0] < 4 && boot[5] < 8) reserved = boot[5];
    memset(list, 0xE5, sizeof list);
    track = dsk_track(reserved);
    for (int want = first; want < first + 9 && got < sizeof list; want++)
        for (int i = 0; i < 29; i++) if ((s = dsk_sector(track, i, &id, &n)) && id == want) {
            if (n > sizeof list - got) n = sizeof list - got;
            memcpy(list + got, s, n);
            got += n;
            break;
        }
    for (int i = 0; i < 64; i++) {
        const uint8_t *const e = list + i * 32;
        char name[12];
        bool good = e[0] < 16;
        for (int j = 1; j < 12; j++) if ((e[j] & 127) < 32) good = false;
        if (!good || (e[12] & 31) || e[14]) continue;    /* the first extent has the name */
        for (int j = 0; j < 11; j++) name[j] = (char)(e[1 + j] & 127);
        name[11] = 0;
        {
            char text[16];
            snprintf(text, sizeof text, "%.8s.%.3s", name, name + 8);
            if (files < 40) print(2 + row / 2, row & 1 ? 17 : 1, text, 14, !strncmp(name, "DISK       ", 11) ? 6 : 5);
            row++;
        }
        files++;
    }
    if (files) {
        print(0, 1, "Drive A:", 30, 7);
        snprintf(to->detail + strlen(to->detail), sizeof to->detail - strlen(to->detail), ", %d file%s", files, files == 1 ? "" : "s");
    } else {
        print(0, 1, "No directory:", 30, 7);
        print(1, 1, "the +3's Loader starts it", 30, 7);
    }
}

/* ---- the others ------------------------------------------------------------------------------- */

static void ay_text(size_t at, char *out, size_t room)
{
    size_t from;
    out[0] = 0;
    if (!in(at, 2)) return;
    from = at + (size_t)(int16_t)(file[at] << 8 | file[at + 1]);
    for (size_t i = 0; i + 1 < room && in(from + i, 1) && file[from + i]; i++) {
        out[i] = file[from + i] >= 32 && file[from + i] < 127 ? (char)file[from + i] : ' ';
        out[i + 1] = 0;
    }
}

static void ay(void)
{
    char text[33];
    int songs, row = 5;
    size_t list;
    snprintf(to->what, sizeof to->what, "AY music");
    clear(0x07, 0);
    if (!in(0, 20) || memcmp(file, "ZXAYEMUL", 8)) return;
    songs = file[16] + 1;
    snprintf(to->detail, sizeof to->detail, "%d tune%s", songs, songs == 1 ? "" : "s");
    ay_text(12, text, sizeof text);
    print(1, 1, text, 30, 6);
    ay_text(14, text, sizeof text);
    print(3, 1, text, 30, 5);
    list = 18 + (size_t)(int16_t)(file[18] << 8 | file[19]);
    for (int i = 0; i < songs && row < 23; i++) {
        ay_text(list + (size_t)i * 4, text, 31);
        if (i == 0) snprintf(to->title, sizeof to->title, "%s", text);
        print(row++, 1, text, 30, 4);
    }
}

static void dck(void)
{
    int chunks = 0;
    snprintf(to->what, sizeof to->what, "Timex cartridge");
    clear(0x07, 0);
    print(1, 1, "TIMEX COMMAND CARTRIDGE", 30, 6);
    if (in(0, 9)) for (int i = 1; i < 9; i++) if (file[i] & 2) chunks++;
    snprintf(to->detail, sizeof to->detail, "%d KB, for the TC2068", chunks * 8);
}

static void rzx(void)
{
    char creator[24], inside[8];
    snprintf(to->what, sizeof to->what, "Recording");
    clear(0x07, 0);
    print(1, 1, "A GAME, PLAYED BY SOMEBODY", 30, 6);
    if (!rzx_describe(file, have, creator, inside)) return;
    print(3, 1, "Recorded with", 30, 5);
    print(4, 1, creator, 30, 7);
    print(6, 1, inside[0] ? "The snapshot is in it" : "It needs its snapshot beside it", 31, 5);
    snprintf(to->detail, sizeof to->detail, "%s", creator);
}

static void rom(void)
{
    snprintf(to->what, sizeof to->what, "Cartridge");
    clear(0x07, 0);
    print(1, 1, "INTERFACE 2 CARTRIDGE", 30, 6);
    if (size != 16384 && size != 8192) print(3, 1, "It is not one: 16 KB they have", 30, 2);
    snprintf(to->detail, sizeof to->detail, "%u KB", (unsigned)(size / 1024));
}

/* sectors of 543 bytes: a header with the cartridge's name, then a record with the file's */
static void mdr(void)
{
    int row = 3, spare = 0;
    char name[11] = "";
    snprintf(to->what, sizeof to->what, "Microdrive cartridge");
    clear(0x07, 0);
    for (size_t at = 0; in(at, 543); at += 543) {
        const uint8_t *const h = file + at, *const r = h + 15;
        char f[11];
        if (!name[0] && h[0] & 1) { for (int i = 0; i < 10; i++) name[i] = h[4 + i] >= 32 && h[4 + i] < 127 ? (char)h[4 + i] : ' '; print(1, 1, name, 30, 6); }
        if (!(r[0] & 2) && !r[2] && !r[3]) spare++;
        if (r[0] & 1 || r[1] || !(r[2] | r[3]) || r[4] < 32 || row > 22) continue;    /* only a file's first record */
        for (int i = 0; i < 10; i++) f[i] = r[4 + i] >= 32 && r[4 + i] < 127 ? (char)r[4 + i] : ' ';
        f[10] = 0;
        print(row++, 1, f, 30, 4);
    }
    for (size_t n = strlen(name); n && name[n - 1] == ' ';) name[--n] = 0;
    snprintf(to->title, sizeof to->title, "%s", name);
    snprintf(to->detail, sizeof to->detail, "%d KB free", spare / 2);
}

void zxinfo_parse(zxinfo_t *out, const char *name, const uint8_t *data, size_t there, size_t whole, const uint8_t *font)
{
    const zxf_kind_t k = zxinfo_kind(name);
    memset(out, 0, sizeof *out);
    to = out;
    file = data;
    have = there;
    size = whole;
    letters = font;
    switch (k) {
    case ZXF_SNA: sna(); break;
    case ZXF_Z80: z80(); break;
    case ZXF_SZX: szx(); break;
    case ZXF_TAP: tap(); break;
    case ZXF_TRD: case ZXF_FDI: case ZXF_UDI: trdos(k); break;
    case ZXF_SCL: scl(); break;
    case ZXF_DSK: dsk(); break;
    case ZXF_DCK: dck(); break;
    case ZXF_AY: ay(); break;
    case ZXF_RZX: rzx(); break;
    case ZXF_ROM: rom(); break;
    case ZXF_MDR: mdr(); break;
    default: break;
    }
}
