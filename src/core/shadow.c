/*
 * frank-spectrum: what has a ROM over the machine's: Multiface, Interface 1; and which one is there
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "microdrive.h"
#include "zx.h"
#include "zxnet.h"

/* ---- Multiface: 8 KB of ROM, 8 of RAM. The button: an NMI, and at its #0066 they are in. ---- */

static struct {
    const uint8_t *rom;
    uint8_t *ram;
    bool in, pressed, awake;        /* awake: since the button its ports answer (the 128's and the 3's) */
} mf;

bool multiface_plug(const uint8_t *rom)
{
    if (!mf.ram) {
        if (!(mf.ram = disk_malloc(8192))) return false;
        memset(mf.ram, 0, 8192);
    }
    mf.rom = rom;
    mf.in = mf.pressed = mf.awake = false;
    zx.shadow = SHADOW_MULTIFACE;
    zx.extras |= EXTRA_SHADOW;
    zx_map();
    return true;
}

static void mf_page(bool in)
{
    if (mf.in == in) return;
    mf.in = in;
    zx_map();
}

/* The One is in with #9F and out with #1F; the 128 in with #BF, out with #3F; the 3 the other way round, and tells
 * what was written to the paging ports last. */
static bool mf_in(uint16_t port, uint8_t *v)
{
    const uint8_t low = (uint8_t)port;
    const uint8_t paging = zx.model->paging;
    if (paging == PAGING_48) {
        if (low == 0x9F) mf_page(true);
        else if (low == 0x1F) mf_page(false);
        return false;                               /* #1F is a Kempston joystick as well */
    }
    if (!mf.awake || (low != 0xBF && low != 0x3F)) return false;
    *v = 0xFF;
    if (paging == PAGING_PLUS3) {
        mf_page(low == 0x3F);
        if (low == 0x3F) *v = port >> 8 == 0x7F ? zx.p7ffd : port >> 8 == 0x1F ? zx.p1ffd : 0xFF;
    } else {
        mf_page(low == 0xBF);
        if (low == 0xBF) *v = zx.p7ffd & 8 ? 0xFF : 0x7F;
    }
    return true;
}

/* ---- Interface 1: its ROM is in after the fetch at #0008 or #1708, and out after #0700 ---- */

static struct {
    const uint8_t *rom;
    bool in;
    uint8_t control;
} if1;

typedef struct {
    uint8_t *data;                  /* MDR_SIZE */
    uint8_t formatted[2 * 256];     /* 1: this head's or record's preamble has been written */
    uint8_t preamble[2 * 256];      /* how far it is */
    bool motor, changed;
    uint8_t last;
    int head, done, most, gap, sync;
} drive_t;
static drive_t *drives;

bool if1_plug(const uint8_t *rom)
{
    if (!drives) {
        if (!(drives = disk_malloc(MICRODRIVES * sizeof *drives))) return false;
        memset(drives, 0, MICRODRIVES * sizeof *drives);
    }
    if1.rom = rom;
    if1.in = false;
    zx.shadow = SHADOW_IF1;
    zx.extras |= EXTRA_SHADOW;
    zx_map();
    return true;
}

bool mdr_there(int n) { return drives && drives[n].data; }
bool mdr_changed(int n) { return mdr_there(n) && drives[n].changed; }
const uint8_t *mdr_data(int n, size_t *size) { *size = MDR_SIZE; return mdr_there(n) ? drives[n].data : NULL; }
void mdr_saved(int n) { if (drives) drives[n].changed = false; }

void mdr_eject(int n)
{
    if (!drives) return;
    free(drives[n].data);
    memset(&drives[n], 0, sizeof drives[n]);
}

bool mdr_insert(int n, const uint8_t *data, size_t size)
{
    drive_t *const d = drives + n;
    if (!drives || n < 0 || n >= MICRODRIVES || (data && (size < MDR_SECTOR * 10 || (size % MDR_SECTOR > 1) || size > MDR_SIZE))) return false;
    mdr_eject(n);
    if (!(d->data = disk_malloc(MDR_SIZE))) return false;
    memset(d->data, 0xFF, MDR_SIZE);
    d->data[MDR_SIZE - 1] = 0;
    if (data) {
        const size_t sectors = size / MDR_SECTOR;
        memcpy(d->data, data, sectors * MDR_SECTOR);
        if (size % MDR_SECTOR) d->data[MDR_SIZE - 1] = data[size - 1];
        memset(d->formatted, 1, sectors);
        memset(d->formatted + 256, 1, sectors);
    }
    d->gap = d->sync = 15;
    d->most = 15;
    return true;
}

static void forward(drive_t *d) { if (++d->head >= MDR_SECTOR * MDR_SECTORS) d->head = 0; }
static int part(const drive_t *d) { return d->head / MDR_SECTOR + (d->head % MDR_SECTOR < 15 ? 0 : 256); }

/* to where the next header (15 bytes) or record (528) begins */
static void next_part(void)
{
    for (drive_t *d = drives; d < drives + MICRODRIVES; d++) {
        if (!d->motor || !d->data) continue;
        while (d->head % MDR_SECTOR && d->head % MDR_SECTOR != 15) forward(d);
        d->done = 0;
        d->most = d->head % MDR_SECTOR ? 528 : 15;
    }
}

static uint32_t clock_now(void) { return zx.frames * zx.frame_t + (uint32_t)zx.io_t; }

static bool if1_in(uint16_t port, uint8_t *v)
{
    *v = 0xFF;
    switch (port & 0x18) {
    case 0x00:                                      /* #E7: what is under the head */
        for (drive_t *d = drives; d < drives + MICRODRIVES; d++) if (d->motor && d->data) {
            /* FORMAT's records are longer than the file's, and it reads them so: the same to their end */
            if (d->done < d->most) {
                d->last = d->data[d->head];
                forward(d);
                d->done++;
            }
            *v &= d->last;
        }
        return true;
    case 0x08:                                      /* #EF: GAP and SYNC low when something comes, WRITE PROTECT low */
        for (drive_t *d = drives; d < drives + MICRODRIVES; d++) if (d->motor && d->data) {
            if (d->formatted[part(d)]) {
                if (d->gap) d->gap--;
                else {
                    *v &= 0xF9;
                    if (d->sync) d->sync--;
                    else d->gap = d->sync = 15;
                }
            }
            if (d->data[MDR_SIZE - 1]) *v &= 0xFE;
        }
        *v &= 0xF7;                                 /* nobody is at the RS232 */
        next_part();
        return true;
    case 0x10: *v = 0x7E | (if1.control & 1 ? 0 : zxnet_in(clock_now())); return true;     /* #F7 */
    default: return false;
    }
}

static bool if1_out(uint16_t port, uint8_t v)
{
    switch (port & 0x18) {
    case 0x00:
        for (drive_t *d = drives; d < drives + MICRODRIVES; d++) if (d->motor && d->data && !d->data[MDR_SIZE - 1]) {
            const int p = part(d);
            /* ten 0 and two FF, which are not in the file */
            if (d->done < 12) {
                if (v == (d->done < 10 ? 0x00 : 0xFF)) d->preamble[p]++;
                if (!d->done) d->preamble[p] = v == 0;
                if (d->done == 11) d->formatted[p] = d->preamble[p] == 12;
            } else if (d->done < d->most + 12) {
                d->data[d->head] = v;
                d->changed = true;
                forward(d);
            }
            d->done++;
        }
        return true;
    case 0x08:
        if (if1.control & 2 && !(v & 2)) {          /* CLK falls: which drive runs moves on by one */
            for (int i = MICRODRIVES - 1; i > 0; i--) drives[i].motor = drives[i - 1].motor;
            drives[0].motor = !(v & 1);
        }
        if1.control = v;
        if (!(v & 1)) zxnet_control(v);
        next_part();
        return true;
    case 0x10: if (!(if1.control & 1)) zxnet_out(clock_now(), v); return true;
    default: return false;
    }
}

/* ---- whichever is there ---- */

void shadow_unplug(void)
{
    if (zx.shadow == SHADOW_DIVMMC) divmmc_unplug();
    zx.shadow = SHADOW_NONE;
    zx.extras &= ~(uint32_t)EXTRA_SHADOW;
    mf.in = if1.in = false;
    zx_map();
}

void shadow_reset(void)
{
    divmmc_reset();
    mf.in = mf.pressed = mf.awake = if1.in = false;
    if1.control = 0;
    zxnet_reset();
    if (drives) for (int i = 0; i < MICRODRIVES; i++) drives[i].motor = false;
}

static void over(const uint8_t *low, uint8_t *high, const uint8_t *high_rom)
{
    zx.rd[0] = (uint8_t *)low;
    zx.rd[1] = high ? high : (uint8_t *)high_rom;
    zx.wr[0] = NULL;
    zx.wr[1] = high;
    for (int i = 0; i < 2; i++) zx.contended[i] = 0, zx.watch[i] = 0;
    zx.basic_in = false;
}

void shadow_map(void)
{
    if (zx.shadow == SHADOW_DIVMMC) divmmc_map();
    else if (mf.in) over(mf.rom, mf.ram, NULL);
    else if (if1.in) over(if1.rom, NULL, if1.rom);
}

void shadow_traps(void **page)
{
    if (zx.shadow == SHADOW_DIVMMC) divmmc_traps(page);
    else if (zx.shadow == SHADOW_MULTIFACE) page[0] = NULL;
    else page[if1.in ? 0x07 : 0x00] = page[0x17] = NULL;
}

ZX_FAST void shadow_before(uint16_t a)
{
    if (zx.shadow == SHADOW_DIVMMC) divmmc_before(a);
    else if (zx.shadow == SHADOW_MULTIFACE && a == 0x66 && mf.pressed) {
        mf.pressed = false;
        mf_page(true);
    }
}

ZX_FAST void shadow_after(uint16_t a)
{
    if (zx.shadow == SHADOW_DIVMMC) divmmc_after(a);
    else if (zx.shadow == SHADOW_IF1 && (if1.in ? a == 0x0700 : a == 0x0008 || a == 0x1708)) {
        if1.in = !if1.in;
        zx_map();
    }
}

bool shadow_in_now(void) { return mf.in || if1.in || (zx.shadow == SHADOW_DIVMMC && zx.rd[1] && zx.wr[1] && !zx.low_ram && !(zx.p1ffd & 1)); }
void shadow_button(void) { if (zx.shadow == SHADOW_MULTIFACE) mf.pressed = mf.awake = true; }

bool shadow_in(uint16_t port, uint8_t *v)
{
    if (zx.shadow == SHADOW_DIVMMC) return divmmc_in(port, v);
    if (zx.shadow == SHADOW_MULTIFACE) return mf_in(port, v);
    return (port & 0x18) != 0x18 && port & 1 && if1_in(port, v);
}

bool shadow_out(uint16_t port, uint8_t v)
{
    if (zx.shadow == SHADOW_DIVMMC) return divmmc_out(port, v);
    if (zx.shadow == SHADOW_IF1) return (port & 0x18) != 0x18 && port & 1 && if1_out(port, v);
    return false;
}
