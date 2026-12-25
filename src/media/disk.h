/*
 * frank-spectrum: floppy disks, as the bytes that pass under the head
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_DISK_H
#define FRANK_DISK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { DISK_DRIVES = 4, DISK_CYLS = 86, DISK_ROOM = 6400, DISK_LEN = 6250 };

/* a track: the bytes, and a bit for each that is a mark (A1 and C2 with a clock missing) */
typedef struct {
    uint8_t byte[DISK_ROOM];
    uint8_t mark[DISK_ROOM / 8];
} disk_track_t;

typedef struct {
    disk_track_t *track;            /* cylinder * 2 + side; NULL: the drive is empty */
    uint16_t len[DISK_CYLS * 2];    /* bytes in a turn */
    int      cyls;
    bool     protect;
    bool     changed;               /* written to since it was put in, or saved */
    uint8_t  dirty[(DISK_CYLS * 2 + 7) / 8];    /* and which tracks */
    uint8_t  sides;                 /* of the image it came from */
} disk_t;

extern disk_t disk[DISK_DRIVES];
extern uint32_t disk_writes;                /* grows with every byte written to any disk, a +3's too */
extern void *(*disk_malloc)(size_t);        /* malloc, if nobody says otherwise; free() has to take it */

/* TRD, SCL, FDI or UDI, told apart by the name's end or by what is in it. The data
 * is copied. On a failure the drive is empty. */
bool disk_insert(int drive, const char *name, const uint8_t *data, size_t size);
bool disk_blank(int drive);                 /* one that has never been formatted */
void disk_eject(int drive);

/* ---- and back into files ---- */
/* the 16 sectors of 256 bytes of TR-DOS from a track; false: it has not all of them, or
 * other ones too, or a wrong CRC, and a TRD cannot hold it */
bool disk_trd_track(const disk_t *d, int track, uint8_t out[4096]);
/* how many tracks a TRD of it has (160 or more); 0: it cannot be one */
int disk_trd_tracks(const disk_t *d);
/* a UDI: everything as it is. Its size, or written to `to` in pieces: put() false stops it */
size_t disk_udi_size(const disk_t *d);
bool disk_udi(const disk_t *d, bool (*put)(const void *data, size_t n));
void disk_saved(disk_t *d);                 /* nothing is changed any more */

#endif
