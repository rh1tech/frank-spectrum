/*
 * frank-spectrum: a divMMC: 8 KB of ROM and 128 KB of RAM over the machine's ROM, and an SD card
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * It maps itself in after the opcode fetch at one of the ROM's entries (at once for #3Dxx), and out after one
 * from #1FF8 to #1FFF. The card is an SDHC one on SPI, a sector at a time from divmmc_plug()'s functions.
 */
#include <stdlib.h>
#include <string.h>
#include "disk.h"
#include "zx.h"

enum { BLOCK = 512 };

static struct {
    uint8_t rom[8192], ram[16][8192];
    uint32_t sectors, at;
    bool (*get)(uint32_t, uint8_t *);
    bool (*set)(uint32_t, const uint8_t *);
    uint8_t control, command[6], in[BLOCK + 2], out[BLOCK + 8];
    int command_n, in_n, out_n, out_at;
    bool automap, selected, idle, app, stream;
    enum { NO_DATA, TOKEN, DATA } taking;
    bool more;                      /* CMD25: block after block */
} *d;

/* ---- the card ---- */

static void answer(const uint8_t *p, int n) { memcpy(d->out, p, (size_t)n); d->out_n = n; d->out_at = 0; }
static void answer1(uint8_t v) { const uint8_t a[2] = { 0xFF, v }; answer(a, 2); }

/* a byte of delay, R1 if it is the first, the token, the data, a checksum nobody looks at */
static void block(bool first)
{
    int n = 0;
    d->out[n++] = 0xFF;
    if (first) { d->out[n++] = 0; d->out[n++] = 0xFF; }
    d->out_at = 0;
    if (d->at >= d->sectors || !d->get(d->at, d->out + n + 1)) {
        d->out[n++] = 0x08;                         /* out of range */
        d->stream = false;
    } else {
        d->out[n] = 0xFE;
        n += 1 + BLOCK;
        d->out[n++] = 0xFF;
        d->out[n++] = 0xFF;
        d->at++;
    }
    d->out_n = n;
}

static void registers(const uint8_t v[16])
{
    uint8_t a[4 + 18] = { 0xFF, 0x00, 0xFF, 0xFE };
    memcpy(a + 4, v, 16);
    a[20] = a[21] = 0xFF;
    answer(a, 22);
}

static void execute(void)
{
    const uint8_t *const c = d->command;
    const uint32_t arg = (uint32_t)c[1] << 24 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 8 | c[4];
    const bool app = d->app;
    d->app = d->stream = false;
    switch (c[0] & 0x3F) {
    case 0: d->idle = true; answer1(1); break;
    case 1: d->idle = false; answer1(0); break;
    case 8: { const uint8_t a[6] = { 0xFF, d->idle, 0, 0, c[3] & 15, c[4] }; answer(a, 6); break; }
    case 9: {                                       /* CSD version 2.0 */
        const uint32_t size = d->sectors / 1024 ? d->sectors / 1024 - 1 : 0;
        const uint8_t v[16] = { 0x40, 0x0E, 0, 0x32, 0x5B, 0x59, 0, (uint8_t)(size >> 16 & 0x3F), (uint8_t)(size >> 8), (uint8_t)size, 0x7F, 0x80, 0x0A, 0x40, 0, 1 };
        registers(v);
        break;
    }
    case 10: { static const uint8_t v[16] = { 1, 'F', 'K', 'F', 'R', 'A', 'N', 'K', 0x10, 0, 0, 0, 1, 1, 0xA1, 1 }; registers(v); break; }
    case 12: { static const uint8_t a[3] = { 0xFF, 0x00, 0xFF }; answer(a, 3); break; }
    case 13: { static const uint8_t a[3] = { 0xFF, 0x00, 0x00 }; answer(a, 3); break; }
    case 16: case 59: answer1(d->idle); break;
    case 17: d->at = arg; block(true); break;
    case 18: d->at = arg; d->stream = true; block(true); break;
    case 24: case 25:
        d->at = arg;
        d->more = (c[0] & 0x3F) == 25;
        if (arg >= d->sectors) { answer1(0x40); break; }
        d->taking = TOKEN;
        answer1(0);
        break;
    case 41: if (app) d->idle = false; answer1(app ? 0 : 4); break;
    case 55: d->app = true; answer1(d->idle); break;
    case 58: { const uint8_t a[6] = { 0xFF, d->idle, 0xC0, 0xFF, 0x80, 0 }; answer(a, 6); break; }
    default: answer1(4 | d->idle); break;           /* it does not know that one */
    }
}

static void sent(uint8_t v)
{
    if (!d->selected) return;
    if (d->taking == TOKEN && !d->command_n) {
        if (v == (d->more ? 0xFC : 0xFE)) { d->taking = DATA; d->in_n = 0; return; }
        if (d->more && v == 0xFD) { static const uint8_t a[2] = { 0xFF, 0x00 }; d->taking = NO_DATA; answer(a, 2); return; }
    } else if (d->taking == DATA) {
        d->in[d->in_n++] = v;
        if (d->in_n < BLOCK + 2) return;
        {
            const bool ok = d->at < d->sectors && d->set(d->at, d->in);
            const uint8_t a[3] = { ok ? 0x05 : 0x0D, 0x00, 0xFF };
            answer(a, 3);
            d->at++;
            d->taking = d->more ? TOKEN : NO_DATA;
        }
        return;
    }
    if (!d->command_n && (v & 0xC0) != 0x40) return;
    d->command[d->command_n++] = v;
    if (d->command_n < 6) return;
    d->command_n = 0;
    d->taking = NO_DATA;
    execute();
}

static uint8_t got(void)
{
    if (!d->selected) return 0xFF;
    if (d->out_at >= d->out_n) {
        if (!d->stream) return 0xFF;
        block(false);
    }
    return d->out[d->out_at++];
}

/* ---- the memory ---- */

void divmmc_map(void)
{
    const bool conmem = d->control & 0x80, mapram = d->control & 0x40;
    const unsigned bank = d->control & 15;
    if (!conmem && !d->automap) return;
    zx.rd[0] = conmem || !mapram ? d->rom : d->ram[3];
    zx.wr[0] = NULL;
    zx.rd[1] = d->ram[bank];
    zx.wr[1] = !conmem && mapram && bank == 3 ? NULL : d->ram[bank];
    for (int i = 0; i < 2; i++) zx.contended[i] = 0, zx.watch[i] = 0;
    zx.basic_in = false;
}

/* the pages whose fetches it has to see */
void divmmc_traps(void **page)
{
    if (d->automap) { page[0x1F] = NULL; return; }
    page[0x00] = page[0x04] = page[0x05] = page[0x3D] = NULL;
}

ZX_FAST void divmmc_before(uint16_t a)
{
    if (a >> 8 != 0x3D || d->automap) return;
    d->automap = true;
    zx_map();
}

ZX_FAST void divmmc_after(uint16_t a)
{
    if (d->automap) {
        if ((a & 0xFFF8) != 0x1FF8) return;
        d->automap = false;
    } else {
        if (a != 0 && a != 8 && a != 0x38 && a != 0x66 && a != 0x4C6 && a != 0x562) return;
        d->automap = true;
    }
    zx_map();
}

bool divmmc_out(uint16_t port, uint8_t v)
{
    switch (port & 0xFF) {
    case 0xE3:
        d->control = v | (d->control & 0x40);       /* MAPRAM stays until the power goes */
        zx_map();
        return true;
    case 0xE7:
        d->selected = !(v & 1);
        if (!d->selected) { d->command_n = d->out_n = d->out_at = 0; d->taking = NO_DATA; d->stream = false; }
        return true;
    case 0xEB: sent(v); return true;
    default: return false;
    }
}

bool divmmc_in(uint16_t port, uint8_t *v)
{
    if ((port & 0xFF) != 0xEB) return false;
    *v = got();
    return true;
}

void divmmc_reset(void)
{
    if (!d) return;
    d->control &= 0x40;
    d->automap = d->selected = d->stream = false;
    d->command_n = d->out_n = d->out_at = 0;
    d->taking = NO_DATA;
}

bool divmmc_plug(const uint8_t *rom, uint32_t sectors, bool (*get)(uint32_t, uint8_t *), bool (*set)(uint32_t, const uint8_t *))
{
    if (!d) {
        if (!(d = disk_malloc(sizeof *d))) return false;
        memset(d, 0, sizeof *d);
        d->idle = true;
    }
    memcpy(d->rom, rom, sizeof d->rom);
    d->sectors = sectors;
    d->get = get;
    d->set = set;
    divmmc_reset();
    zx.shadow = SHADOW_DIVMMC;
    zx.extras |= EXTRA_SHADOW;
    zx_map();
    return true;
}

void divmmc_unplug(void)
{
    free(d);
    d = NULL;
}
