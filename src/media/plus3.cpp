/*
 * frank-spectrum: a +3's disks: DSK and EDSK images in memory, and the controller's clock
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The controller itself is borrowed: src/borrowed/README.md.
 */
#include <string.h>
#include <stdlib.h>
#include "../borrowed/Upd765.h"
extern "C" {
#include "disk.h"
#include "plus3disk.h"
#include "zx.h"
}

namespace {

struct Image {
    uint8_t *data;
    uint32_t size;
    bool changed;
    DskImage dsk;
    uint8_t window[512];
};

Image image[2];
Upd765 fdc;

bool rd(void *ctx, uint32_t off, void *to, uint32_t n)
{
    const Image *const i = static_cast<Image *>(ctx);
    if (off > i->size || n > i->size - off) return false;
    memcpy(to, i->data + off, n);
    return true;
}

bool wr(void *ctx, uint32_t off, const void *from, uint32_t n)
{
    Image *const i = static_cast<Image *>(ctx);
    if (off > i->size || n > i->size - off) return false;
    memcpy(i->data + off, from, n);
    i->changed = true;
    disk_writes++;
    return true;
}

bool sync(void *) { return true; }

uint64_t clock_at(int t) { return static_cast<uint64_t>(static_cast<int64_t>(zx.frames) * zx.frame_t + t); }

void connect()
{
    for (int i = 0; i < 2; i++) {
        /* a +3 has one drive; the second is there as soon as it has a disk */
        fdc.drive[i].present = !i || image[i].data;
        fdc.drive[i].img = image[i].data ? &image[i].dsk : nullptr;
    }
}

bool open(int drive, uint8_t *data, uint32_t size)
{
    Image *const i = &image[drive];
    const DskIo io = { i, rd, wr, sync, size };
    i->data = data;
    i->size = size;
    i->changed = false;
    memset(&i->dsk, 0, sizeof i->dsk);
    dskSetWindow(&i->dsk, i->window, sizeof i->window);
    if (!dskOpen(&i->dsk, io)) {
        plus3_eject(drive);
        return false;
    }
    connect();
    return true;
}

}

extern "C" {

uint8_t plus3_status(int t) { return updReadStatus(&fdc, clock_at(t)); }
uint8_t plus3_in(int t) { return updReadData(&fdc, clock_at(t)); }
void plus3_out(int t, uint8_t value) { updWriteData(&fdc, clock_at(t), value); }
void plus3_motor(bool on) { updSetMotor(&fdc, on); }

void plus3_reset(void)
{
    fdc.speedlock = 0;          /* images without the weak sectors that protection wants */
    updReset(&fdc);
    connect();
}

void plus3_eject(int drive)
{
    if (drive < 0 || drive > 1) return;
    free(image[drive].data);
    image[drive].data = nullptr;
    connect();
}

bool plus3_insert(int drive, const uint8_t *data, size_t size)
{
    uint8_t *copy;
    if (drive < 0 || drive > 1) return false;
    plus3_eject(drive);
    if (size < 512 || size > 4u << 20 || !dskProbe(data, 256) || !(copy = static_cast<uint8_t *>(disk_malloc(size)))) return false;
    memcpy(copy, data, size);
    return open(drive, copy, static_cast<uint32_t>(size));
}

bool plus3_blank(int drive)
{
    const uint32_t size = dskBlankSize(40, 1, 9, 2);
    uint8_t *data;
    if (drive < 0 || drive > 1) return false;
    plus3_eject(drive);
    if (!(data = static_cast<uint8_t *>(disk_malloc(size)))) return false;
    image[drive].data = data;
    image[drive].size = size;
    {
        const DskIo io = { &image[drive], rd, wr, sync, size };
        if (!dskCreateBlank(io, 40, 1, 9, 2, 1, 0xE5)) {
            plus3_eject(drive);
            return false;
        }
    }
    return open(drive, data, size);
}

const uint8_t *plus3_image(int drive, size_t *size, bool *changed)
{
    if (drive < 0 || drive > 1 || !image[drive].data) return nullptr;
    *size = image[drive].size;
    *changed = image[drive].changed;
    return image[drive].data;
}

void plus3_saved(int drive) { if (drive >= 0 && drive < 2) image[drive].changed = false; }

}
