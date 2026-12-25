/*
 * frank-spectrum: the file browser's previews, of files made here, and of broken ones
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zxinfo.h"

static uint8_t file[200000], picture[6912], font[768];
static zxinfo_t z;
static int failed, total;

static void check(bool ok, const char *what)
{
    total++;
    if (!ok) { failed++; printf("wrong: %s (%s | %s | %s)\n", what, z.what, z.title, z.detail); }
}
static void parse(const char *name, size_t n) { zxinfo_parse(&z, name, file, n, n, font); }
static bool shown(void) { return !memcmp(z.screen, picture, sizeof picture); }
/* the letters of a row, by the font: here letter c is eight times c */
static bool says(int row, int col, const char *s)
{
    for (; *s; s++, col++) if (z.screen[(row & 24) << 8 | (row & 7) << 5 | col] != (*s == ' ' ? 0 : *s)) return false;
    return true;
}

static size_t block(size_t at, int flag, const void *data, int n)
{
    file[at] = (uint8_t)(n + 2); file[at + 1] = (uint8_t)((n + 2) >> 8);
    file[at + 2] = (uint8_t)flag;
    memcpy(file + at + 3, data, (size_t)n);
    file[at + 3 + n] = 0;
    return at + (size_t)n + 4;
}

/* cut at every length, and with bytes changed: nothing may be read outside of it (the sanitizer looks) */
static void break_it(const char *name, size_t n)
{
    uint32_t r = 1;
    for (size_t cut = 0; cut <= n; cut += cut < 400 ? 1 : 997) {
        uint8_t *const p = malloc(cut ? cut : 1);
        memcpy(p, file, cut);
        zxinfo_parse(&z, name, p, cut, n, font);
        free(p);
    }
    for (int i = 0; i < 400; i++) {
        const size_t have = n < 24000 ? n : 24000;
        uint8_t *const p = malloc(have);
        memcpy(p, file, have);
        for (int k = 0; k < 6; k++) {
            r = r * 1103515245 + 12345;
            p[(r >> 8) % (k < 4 && have > 300 ? 300 : have)] = (uint8_t)(r >> 24);
        }
        zxinfo_parse(&z, name, p, have, n, font);
        free(p);
    }
}

int main(void)
{
    size_t n;
    for (int c = 33; c < 128; c++) memset(font + (c - 32) * 8, c, 8);
    for (int i = 0; i < 6912; i++) picture[i] = (uint8_t)(i * 7 + 1);

    memcpy(file + 27, picture, 6912); file[26] = 5;
    parse("a.sna", 49179);
    check(shown() && z.border == 5 && !strcmp(z.what, "Snapshot, 48K"), "SNA 48K");
    break_it("a.sna", 49179);
    memset(file, 0, sizeof file);
    file[49181] = 8 | 1;                    /* bank 7 is shown, bank 1 paged: the rest are 0 3 4 6 7 */
    memcpy(file + 49183 + 4 * 16384, picture, 6912);
    parse("a.SNA", 131103);
    check(shown() && !strcmp(z.what, "Snapshot, 128K"), "SNA 128K, the second screen");

    memset(file, 0, sizeof file);
    file[7] = 0x80; file[12] = 0x22;        /* PC; border 1, packed */
    n = 30;
    for (int i = 0; i < 6912; i++) file[n++] = picture[i];
    memcpy(file + n, "\xED\xED\xFF\0\0\xED\xED\0", 8);
    parse("a.z80", n + 8);
    check(shown() && z.border == 1, "Z80 version 1");
    break_it("a.z80", n + 8);
    memset(file, 0, sizeof file);
    file[30] = 54; file[34] = 4; file[35] = 8;
    memcpy(file + 86, "\5\0\3\xED\xED\5\1\7", 8);    /* page 3, then page 10: 6912 times 7 */
    n = 94;
    file[n + 2] = 10;
    for (int i = 0; i < 28; i++) memcpy(file + n + 3 + i * 4, "\xED\xED\xFF\7", 4);
    file[n] = 28 * 4;
    parse("a.z80", n + 3 + 28 * 4);
    check(z.screen[0] == 7 && z.screen[6911] == 7 && !strcmp(z.what, "Snapshot, 128K"), "Z80 version 3, the second screen");
    break_it("a.z80", n + 3 + 28 * 4);

    memset(file, 0, sizeof file);
    memcpy(file, "ZXST\1\4\2\0SPCR\4\0\0\0\3\x08\0\0RAMP\3\x40\0\0\0\0\7", 31);
    memcpy(file + 31, picture, 6912);
    parse("a.szx", 31 + 16384);
    check(shown() && z.border == 3 && !strcmp(z.what, "Snapshot, 128K"), "SZX, the second screen");
    break_it("a.szx", 31 + 16384);

    memset(file, 0, sizeof file);
    n = block(0, 0, "\0manic     \x10\0\0\0\0\0", 17);
    n = block(n, 255, picture, 16);
    n = block(n, 0, "\3screen    \0\x1B\0\x40\0\0", 17);
    parse("a.tap", n);
    check(!strcmp(z.title, "manic") && !strcmp(z.detail, "3 blocks") && says(2, 1, "Program manic"), "TAP without a picture");
    n = block(n, 255, picture, 6912);
    n = block(n, 255, picture, 99);
    parse("a.tap", n);
    check(shown() && !strcmp(z.detail, "5 blocks"), "TAP with one");
    break_it("a.tap", n);

    memset(file, 0, sizeof file);
    memcpy(file, "boot    B\0\0\0\0\1\0\1" "\1gone   C\0\0\0\0\2\1\1" "pic     C\0@\0\x1B\x1B\3\1", 48);
    memcpy(file + 0x8F5, "MYDISK  ", 8); file[0x8E7] = 0x10; file[0x8E5] = 100;
    parse("a.trd", 655360 > sizeof file ? sizeof file : 655360);
    check(!strcmp(z.title, "MYDISK") && !strcmp(z.detail, "2 files, 25 KB free") && says(2, 0, "boot    <B>  1") && says(2, 17, "pic      C  27"), "TRD");
    break_it("a.trd", 4096);
    file[0x8E7] = 0;
    parse("a.trd", 4096);
    check(says(0, 0, "Not a TR-DOS disk"), "a TRD that is none");

    memset(file, 0, sizeof file);
    memcpy(file, "SINCLAIR\2first   C\0\200\0\2\2second  C\0\200\0\3\3", 37);
    parse("a.scl", 1400);
    check(!strcmp(z.detail, "2 files") && says(2, 17, "second   C   3"), "SCL");
    check(z.programs == 0, "SCL: no program");
    break_it("a.scl", 1400);
    file[9 + 14 + 8] = 'B';
    parse("a.scl", 1400);
    check(z.programs == 1 && !strcmp(z.run, "second  "), "SCL: its only program");
    memcpy(file + 9, "boot    B", 9);
    parse("a.scl", 1400);
    check(z.programs == -1, "SCL: a boot");

    /* an extended DSK: two tracks of nine sectors, the directory in the second */
    memset(file, 0, sizeof file);
    memcpy(file, "EXTENDED CPC DSK File\r\nDisk-Info\r\n", 34);
    file[0x30] = 40; file[0x31] = 1;
    memset(file + 0x34, 0x13, 40);
    for (int t = 0; t < 2; t++) {
        uint8_t *const p = file + 256 + t * 0x1300;
        memcpy(p, "Track-Info\r\n", 12);
        p[0x15] = 9;
        for (int i = 0; i < 9; i++) { p[0x18 + i * 8] = (uint8_t)t; p[0x1A + i * 8] = (uint8_t)(i + 1); p[0x1B + i * 8] = 2; p[0x1F + i * 8] = 2; }
        memset(p + 256, 0xE5, 9 * 512);
    }
    memcpy(file + 512 + 0x1300, "\0DISK       \0\0\0\1", 16);
    memcpy(file + 512 + 0x1300 + 32, "\0GAME    BIN\0\0\0\x80", 16);
    memcpy(file + 512 + 0x1300 + 64, "\0GAME    BIN\1\0\0\x80", 16);
    parse("a.dsk", 256 + 0x1300 * 40);
    check(!strcmp(z.detail, "40 tracks, 1 side, 2 files") && says(2, 1, "DISK    .") && says(2, 17, "GAME    .BIN"), "DSK");
    break_it("a.dsk", 256 + 0x1300 * 2);

    memset(file, 0, sizeof file);
    memcpy(file, "ZXAYEMUL", 8);
    file[13] = 28; file[15] = 34; file[16] = 0; file[19] = 32; file[51] = 20;
    memcpy(file + 40, "Someone", 8); memcpy(file + 48, "x", 2); memcpy(file + 70, "A tune", 7);
    parse("a.ay", 100);
    check(says(1, 1, "Someone") && !strcmp(z.title, "A tune") && !strcmp(z.detail, "1 tune"), "AY");
    break_it("a.ay", 100);
    break_it("a.fdi", 100);
    memset(file, 0, 9); memset(file + 1, 2, 2);
    parse("a.dck", 9 + 16384);
    check(!strncmp(z.detail, "16 KB", 5), "DCK");
    /* random ones, by every name */
    {
        static const char *const names[] = { "a.sna", "a.z80", "a.szx", "a.tzx", "a.pzx", "a.tap", "a.trd", "a.scl", "a.fdi", "a.udi", "a.dsk", "a.dck", "a.ay" };
        static const char *const magic[] = { "", "", "ZXST\1\4\2", "ZXTape!\x1A\1\24\x10", "PZXT", "", "", "SINCLAIR", "FDI", "UDI!", "EXTENDED", "", "ZXAYEMUL" };
        uint32_t r = 7;
        for (int i = 0; i < 40; i++) for (int k = 0; k < 13; k++) {
            for (int j = 0; j < 3000; j++) { r = r * 1103515245 + 12345; file[j] = (uint8_t)(i & 1 ? r >> 28 : r >> 24); }
            memcpy(file, magic[k], strlen(magic[k]));
            break_it(names[k], 3000);
        }
    }
    printf("%s: previews, %d checks, %d wrong\n", failed ? "FAIL" : "PASS", total, failed);
    return failed != 0;
}
