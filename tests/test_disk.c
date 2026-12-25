/*
 * frank-spectrum: the disk controller by its ports, and the image formats
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "zx.h"

static uint8_t fb[ZX_FB] __attribute__((aligned(4))), rom[32768], image[655360], got[8192];
static int64_t now;
static int failed, total;

static void check(bool ok, const char *what)
{
    total++;
    if (!ok) { failed++; printf("wrong: %s\n", what); }
}

static uint8_t in(uint8_t port)
{
    zx.frames = (uint32_t)(now / zx.frame_t);
    now += 20;
    return fdc_in((int)((now - 20) % zx.frame_t), port);
}
static void out(uint8_t port, uint8_t v)
{
    zx.frames = (uint32_t)(now / zx.frame_t);
    now += 20;
    fdc_out((int)((now - 20) % zx.frame_t), port, v);
}

/* the command, its data; how many bytes. `to`: they are for the disk */
static uint8_t file[2 << 20];
static size_t file_n;
static bool put(const void *data, size_t n)
{
    if (n > sizeof file - file_n) return false;
    memcpy(file + file_n, data, n);
    file_n += n;
    return true;
}

static int run(uint8_t command, uint8_t *data, int max, bool to)
{
    int n = 0;
    out(0x1F, command);
    for (int64_t end = now + 5 * 3500000; now < end;) {
        const uint8_t v = in(0xFF);
        if (v & 0x40) {
            if (to) out(0x7F, n < max ? data[n] : 0x4E);
            else {
                const uint8_t b = in(0x7F);
                if (n < max) data[n] = b;
            }
            n++;
        } else if (v & 0x80) return n;
    }
    check(false, "a command does not end");
    return n;
}

static double ms(int64_t from) { return (double)(now - from) * 1000 / zx.model->cpu_hz; }

static void sectors(const char *what)
{
    bool ok = true;
    for (int track = 0; track < 160; track += 53) {
        out(0xFF, (uint8_t)(track & 1 ? 0x2C : 0x3C));
        out(0x7F, (uint8_t)(track / 2));
        run(0x1C, NULL, 0, false);
        ok &= !(in(0x1F) & 0x98) && in(0x3F) == track / 2;
        for (int s = 1; s <= 16; s++) {
            out(0x5F, (uint8_t)s);
            ok &= run(0x80, got, 256, false) == 256 && !(in(0x1F) & 0x7F)
                  && !memcmp(got, image + track * 4096 + (s - 1) * 256, 256);
        }
    }
    check(ok, what);
}

/* FDI and UDI of the same disk, made here */
static uint8_t *make_fdi(size_t *size)
{
    const size_t head = 14 + 160 * (7 + 16 * 7);
    uint8_t *const p = calloc(1, head + sizeof image), *h = p + 14;
    memcpy(p, "FDI", 3);
    p[4] = 80; p[6] = 2;
    p[10] = (uint8_t)head; p[11] = (uint8_t)(head >> 8);
    for (int i = 0; i < 160; i++, h += 7 + 16 * 7) {
        const uint32_t from = (uint32_t)i * 4096;
        memcpy(h, &from, 4);
        h[6] = 16;
        for (int j = 0; j < 16; j++) {
            uint8_t *const s = h + 7 + j * 7;
            s[0] = (uint8_t)(i / 2); s[2] = (uint8_t)(j + 1); s[3] = 1; s[4] = 2;
            s[6] = (uint8_t)j;
        }
    }
    memcpy(p + head, image, sizeof image);
    *size = head + sizeof image;
    return p;
}
static uint8_t *make_udi(size_t *size)
{
    uint8_t *const p = calloc(1, 16 + 160 * (3 + 6250 + 782) + 4), *h = p + 16;
    memcpy(p, "UDI!", 4);
    p[9] = 79; p[10] = 1;
    for (int i = 0; i < 160; i++) {
        h[1] = (uint8_t)DISK_LEN; h[2] = DISK_LEN >> 8;
        memcpy(h + 3, disk[0].track[i].byte, DISK_LEN);
        memcpy(h + 3 + DISK_LEN, disk[0].track[i].mark, 782);
        h += 3 + DISK_LEN + 782;
    }
    *size = (size_t)(h - p) + 4;
    return p;
}

int main(void)
{
    int64_t from;
    size_t size;
    uint8_t *p;
    int n;

    for (size_t i = 0; i < sizeof image; i++) image[i] = (uint8_t)(i * 31 + (i >> 8) * 7 + (i >> 16));
    image[0x8E3] = 0x16; image[0x8E7] = 0x10;
    zx.fb = fb;
    zx_init(ZX_PENTAGON, rom);
    now = 1000000;
    out(0xFF, 0x3C);
    check(in(0x1F) & 0x80, "an empty drive is not ready");
    check(disk_insert(0, "a.TRD", image, sizeof image), "TRD goes in");
    run(0x08, NULL, 0, false);
    check(in(0x3F) == 0 && in(0x1F) & 4, "RESTORE ends at track 0");
    sectors("TRD: all of 4 tracks' sectors");
    check(!disk[0].changed, "reading changes nothing");

    /* times: a turn is 200 ms, a step 6, a sector's 256 bytes 8.2 */
    out(0xFF, 0x3C); run(0x08, NULL, 0, false);
    out(0x7F, 20); from = now; run(0x18, NULL, 0, false);
    check(ms(from) > 119 && ms(from) < 122, "20 steps of 6 ms");
    run(0x08, NULL, 0, false);
    while (in(0x1F) & 2) { }
    while (!(in(0x1F) & 2)) { }
    from = now;
    while (in(0x1F) & 2) { }
    check(ms(from) > 3.5 && ms(from) < 4.5, "the index pulse is 4 ms");
    while (!(in(0x1F) & 2)) { }
    check(ms(from) > 199 && ms(from) < 201, "a turn is 200 ms");

    /* what goes wrong */
    out(0x5F, 17); from = now;
    n = run(0x80, got, 256, false);
    check(n == 0 && (in(0x1F) & 0x10) && ms(from) > 800 && ms(from) < 1100, "no sector 17: found out in 5 turns");
    out(0x5F, 1); out(0x1F, 0x80); now += 3500000;
    check((in(0x1F) & 0x05) == 0x04, "nobody took the bytes: LOST DATA");
    disk[0].track[0].byte[100] ^= 1;
    run(0x80, got, 256, false);
    check(in(0x1F) & 8, "a changed byte: CRC error");
    disk[0].track[0].byte[100] ^= 1;
    out(0x5F, 1);
    check(run(0x90, got, 4096, false) == 4096 && !memcmp(got, image, 4096), "sixteen sectors in one command");
    check(run(0xC0, got, 6, false) == 6 && got[0] == 0 && got[3] == 1 && in(0x5F) == got[0], "READ ADDRESS");
    check(run(0xE0, got, 8192, false) == DISK_LEN && !memcmp(got, disk[0].track[0].byte, DISK_LEN), "READ TRACK is a turn of it");
    out(0x1F, 0x80); now += 40000; out(0x1F, 0xD0);
    check(!(in(0x1F) & 1), "FORCE INTERRUPT");

    /* writing */
    out(0x5F, 5);
    for (int i = 0; i < 256; i++) image[4 * 256 + i] = (uint8_t)(255 - i);
    check(run(0xA0, image + 4 * 256, 256, true) == 256 && !(in(0x1F) & 0x7F) && disk[0].changed, "WRITE SECTOR");
    sectors("and what is there now, neighbours too");
    disk[0].protect = true;
    run(0xA0, got, 256, true);
    check(in(0x1F) & 0x40, "a protected disk");
    disk[0].protect = false;

    /* back into files */
    {
        bool all = true;
        for (int i = 0; i < 160; i++) all &= disk_trd_track(&disk[0], i, got) && !memcmp(got, image + i * 4096, 4096);
        check(all && disk_trd_tracks(&disk[0]) == 160, "TRD: every track comes back as it is now");
        check(disk[0].dirty[0] == 1 && !disk[0].dirty[1], "only track 0 has to be saved");
        disk[0].track[7].byte[200] ^= 1;
        check(!disk_trd_track(&disk[0], 7, got) && !disk_trd_tracks(&disk[0]), "a wrong CRC does not go into a TRD");
        disk[0].track[7].byte[200] ^= 1;
        disk_saved(&disk[0]);
        check(!disk[0].changed && !disk[0].dirty[0], "saved");
        file_n = 0;
        check(disk_udi(&disk[0], put) && file_n == disk_udi_size(&disk[0]) && file_n == 16 + 160 * (3 + 6250 + 782) + 4, "UDI: its size");
        check(disk_insert(2, "y.udi", file, file_n) && !memcmp(disk[2].track, disk[0].track, sizeof(disk_track_t) * 160), "UDI: written and read");
        disk_blank(3);
        check(!disk_trd_tracks(&disk[3]), "a disk that was never formatted is no TRD");
        disk_eject(2);
        disk_eject(3);
        check(disk_insert(2, "short.trd", image, 30 * 4096) && disk_trd_tracks(&disk[2]) == 160, "a short TRD is a whole disk");
        image[0x8E3] = 0x18;
        check(disk_insert(2, "one.trd", image, 80 * 4096) && disk_trd_tracks(&disk[2]) == 80 && disk[2].sides == 1
              && disk_trd_track(&disk[2], 14, got) && !memcmp(got, image + 7 * 4096, 4096), "one side: its tracks are every other one");
        image[0x8E3] = 0x16;
        disk_eject(2);
    }

    p = make_udi(&size);
    check(disk_insert(1, "x.udi", p, size) && !memcmp(disk[1].track, disk[0].track, sizeof(disk_track_t) * 160 ), "UDI: the same tracks");
    free(p);
    p = make_fdi(&size);
    check(disk_insert(0, "x.fdi", p, size), "FDI goes in");
    sectors("FDI: all of 4 tracks' sectors");
    check(!disk_insert(0, "x.fdi", p, size - 5000) && !disk[0].track, "a short FDI is refused");
    free(p);
    {
        static uint8_t scl[9 + 28 + 5 * 256 + 4];
        memcpy(scl, "SINCLAIR\2first   C\0\200\0\2\2second  C\0\200\0\3\3", 37);
        memcpy(scl + 37, image + 4096, 5 * 256);
        check(disk_insert(0, "x.scl", scl, sizeof scl), "SCL goes in");
        out(0xFF, 0x3C); run(0x08, NULL, 0, false);
        out(0x5F, 1); run(0x80, got, 256, false);
        check(!memcmp(got + 16, "second  C", 9) && got[29] == 3 && got[30] == 2 && got[31] == 1, "SCL: the catalogue");
        out(0xFF, 0x2C); out(0x5F, 3);
        check(run(0x80, got, 256, false) == 256 && !memcmp(got, image + 4096 + 512, 256), "SCL: the second file");
    }
    printf("%s: disk, %d checks, %d wrong\n", failed ? "FAIL" : "PASS", total, failed);
    return failed != 0;
}
