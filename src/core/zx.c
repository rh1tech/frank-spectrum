/*
 * frank-spectrum: the bus, the memory map and the frame
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Memory that nobody watches is in the tables of z80-core and costs no call.
 * The functions here are for the rest: contended banks, and writes to the banks
 * the ULA can show. A wait is taken from the CPU's budget, so that now() is
 * right for the next access of the same instruction as well.
 */
#include <string.h>
#include "zx.h"

zx_t zx;
uint8_t zx_ram[8][16384] __attribute__((aligned(4)));
uint8_t *zx_more;
static const uint8_t nothing[8192] = { [0 ... 8191] = 0xFF };
uint8_t *zx_fetch_page[256], *zx_read_page[256], *zx_write_page[256];

/* ---- Time ----------------------------------------------------------------- */

static inline int now(int at)
{
    return zx.end - ((zx.cpu.left + zx.cpu.hold - at + zx.turbo) >> zx.turbo);
}

/* how long the ULA stops the CPU that wants its memory at T-state t */
static inline int delay(int t)
{
    const zx_model_t *const m = zx.model;
    unsigned u = (unsigned)(t - m->contend_t - zx.late);
    if (u >= 192u * m->line_t) return 0;
    return zx.delay[u % m->line_t];
}

/* what happens at t, for the beam's page */
static void note(int t, int n, uint8_t what)
{
    for (; n-- > 0; t++) if (t >= 0 && t < (int)zx.frame_t && zx.trace[t] < what) zx.trace[t] = what;
}

static inline void wait(int at)
{
    const int t = now(at), n = delay(t);
    if (zx.trace) note(t, n, TRACE_HELD);
    zx.cpu.left -= n;
}

/*
 * Scorpion Turbo+ at 7 MHz, by its PLD (as read from the schematics by Xpeccy's
 * author): RAM waits, in T2, for the dot the video leaves free: one in four where it
 * reads the screen, else one in two.
 */
ZX_FAST static void wait_turbo(int at)
{
    const zx_model_t *const m = zx.model;
    const int dot = 2 * zx.end - (zx.cpu.left + zx.cpu.hold - at) - 2 * m->paper_t + 1;
    const bool screen = dot >= 0 && dot < 2 * 192 * m->line_t && dot % (2 * m->line_t) < 256;
    zx.cpu.left -= -dot & (screen ? 3 : 1);
}

ZX_FAST static void stop(unsigned slot, int at)
{
    if (zx.contended[slot] == 2) wait_turbo(at);
    else wait(at);
}

/* 7 MHz or 3.5, from this point of an instruction on */
static void set_turbo(bool on, int at)
{
    const int rest = zx.cpu.left + zx.cpu.hold - at;
    if (on == zx.turbo) return;
    zx.cpu.left = (on ? rest * 2 : (rest + 1) >> 1) + at - zx.cpu.hold;
    zx.turbo = on;
    zx_map();
}

/* ---- Memory --------------------------------------------------------------- */

/* a ProfROM's own logic: a read of #0100 to #010F in the service ROM is of the old plane, and then
 * bits 2 and 3 of the address say which is next */
static void next_plane(uint16_t a)
{
    static const uint8_t next[4][4] = { { 0, 1, 2, 3 }, { 3, 3, 3, 2 }, { 2, 2, 0, 1 }, { 1, 0, 1, 0 } };
    zx.plane = next[a >> 2 & 3][zx.plane];
    zx_map();
}

ZX_FAST uint8_t zx_read(uint16_t a, int at)
{
    const unsigned s = a >> 13;
    uint8_t v;

    if (zx.contended[s]) stop(s, at);
    v = zx.rd[s][a & 0x1FFF];
    if (zx.contended[s] && zx.model->paging == PAGING_PLUS3) {
        zx.bus = v;
        zx.bus_t = now(at + 1);
    }
    if (zx.profrom && a >> 4 == 0x10 && !zx.wr[0]) next_plane(a);
    return v;
}

ZX_FAST uint8_t zx_operand(uint16_t a, int at) { return zx_read(a, at); }

ZX_FAST uint8_t zx_fetch(uint16_t a, int at)
{
    if (zx.trdos && (zx.dos ? a >= 0x4000 : a >> 8 == 0x3D && zx.basic_in)) {
        zx.dos = !zx.dos;
        zx_map();
    }
    if (zx.spy_fetch) for (int i = 0; i < zx.spies; i++) if (zx.spy[i] == a) zx.spied = true;
    if (zx.shadow) shadow_before(a);
    if (zx.model->even_m1 && zx.wr[a >> 13] && now(at) & 1) zx.cpu.left--;
    {
        const uint8_t v = zx_read(a, at);
        if (zx.snowing) ula_snow(now(at));
        if (zx.shadow) shadow_after(a);
        return v;
    }
}

ZX_FAST void zx_write(uint16_t a, uint8_t v, int at)
{
    const unsigned s = a >> 13;
    uint8_t *const to = zx.wr[s];

    if (zx.contended[s]) {
        stop(s, at);
        if (zx.model->paging == PAGING_PLUS3) {
            zx.bus = v;
            zx.bus_t = now(at + 1);
        }
    }
    if (zx.spies && !zx.spy_fetch && a == zx.spy[0]) zx.spied = true;
    if (!to) return;
    if (zx.ahead) {
        ahead_keep(to + (a & 0x1FFF));
        if (!zx.contended[s] && (a & 0x1F00) >= zx.watch[s]) zx_write_page[a >> 8] = to + (a & 0x1F00);
    }
    a &= 0x1FFF;
    if (zx.trace && a < zx.watch[s]) note(now(at) + 2, 1, TRACE_SCREEN);
    /* the byte is there from the second T-state on */
    if (a < zx.watch[s] && to[a] != v) ula_run(now(at) + 2);
    to[a] = v;
}

ZX_FAST void zx_internal(uint16_t a, int at, int n)
{
    if (!zx.model->io_contended || !zx.contended[a >> 13]) return;
    do wait(at++); while (--n);
}

ZX_FAST uint8_t zx_peek(uint16_t a) { return zx.rd[a >> 13][a & 0x1FFF]; }
void zx_poke(uint16_t a, uint8_t v) { if (zx.wr[a >> 13]) zx.wr[a >> 13][a & 0x1FFF] = v; }

ZX_FAST uint8_t *zx_bank(unsigned bank)
{
    bank &= zx.model->ram_banks - 1u;
    return bank < 8 ? zx_ram[bank] : zx_more ? zx_more + (bank - 8) * 16384 : zx_ram[bank & 7];
}

ZX_FAST void zx_map(void)
{
    static const uint8_t special[4][4] = { { 0, 1, 2, 3 }, { 4, 5, 6, 7 }, { 4, 5, 6, 3 }, { 4, 7, 6, 3 } };
    const zx_model_t *const m = zx.model;
    const unsigned p = zx.p7ffd, q = zx.p1ffd;
    unsigned bank[4] = { ~0u, 5, 2, m->paged ? p & 7 : 0 }, rom = m->paged ? p >> 4 & 1 : 0;
    uint8_t *shown;

    zx.mode = 0;
    switch (m->paging) {
    case PAGING_512:
        bank[3] |= (p & 0xC0) >> 3;
        break;
    case PAGING_1024:
        if (!(zx.eff7 & 4)) bank[3] |= (p & 0x20) | (p & 0xC0) >> 3;
        if (zx.eff7 & 8) bank[0] = 0;
        if (zx.eff7 & 1) zx.mode = MODE_16;
        break;
    case PAGING_SCORPION:
        bank[3] |= (q & 0x10) >> 1;
        if (q & 1) bank[0] = 0;
        rom = (q & 2 ? 2 : (zx.dos ? 2 : 0) | rom) + zx.plane * 4u;
        break;
    case PAGING_PLUS3:
        rom |= (q & 4) >> 1;
        if (q & 1) for (int i = 0; i < 4; i++) bank[i] = special[q >> 1 & 3][i];
        break;
    case PAGING_TIMEX:
        zx.mode = zx.dec & 7;
        break;
    default: break;
    }
    zx.screen = zx_ram[m->paged && p & 8 ? 7 : 5];
    zx.screen2 = zx_ram[m->paged && p & 8 ? 6 : 4];
    zx.basic_in = bank[0] == ~0u && rom == m->basic;
    if ((m->paging == PAGING_SCORPION && zx.plane) || zx.if2) zx.basic_in = false;
    for (unsigned i = 0; i < 4; i++) {
        uint8_t *const at = bank[i] != ~0u ? zx_bank(bank[i])
                          : zx.dos && m->paging != PAGING_SCORPION ? (uint8_t *)zx.trdos : zx.if2 && !i ? (uint8_t *)zx.if2 : (uint8_t *)zx.rom + rom * 16384;
        const bool is_ram = bank[i] != ~0u || (zx.low_ram && !i);
        const bool contended = bank[i] < 8 && m->contend_t && m->banks >> bank[i] & 1;
        for (unsigned j = 0; j < 2; j++) {
            const unsigned s = i * 2 + j;
            zx.rd[s] = at + j * 8192;
            zx.wr[s] = is_ram ? zx.rd[s] : NULL;
            zx.contended[s] = contended ? 1 : is_ram && zx.turbo && m->turbo_waits ? 2 : 0;
            zx.watch[s] = 0;
            if (at == zx.screen && (!j || zx.mode)) zx.watch[s] = 0x1B00;
            if (at == zx.screen2 && zx.mode == MODE_16) zx.watch[s] = 0x1800;
        }
    }
    if (m->paging == PAGING_TIMEX) for (unsigned s = 0; s < 8; s++) {
        if (!(zx.hsr >> s & 1)) continue;
        /* all of the eight are the one EXROM */
        shown = !(zx.dec & 0x80) ? zx.dock[s] : m->rom_k > 16 ? (uint8_t *)zx.rom + 16384 : NULL;
        zx.wr[s] = shown && !(zx.dec & 0x80) && zx.dock_ram >> s & 1 ? shown : NULL;
        zx.rd[s] = shown ? shown : (uint8_t *)nothing;
        zx.watch[s] = 0;
        if (!s || s == 1) zx.basic_in = false;
    }
    if (zx.shadow) shadow_map();
    /* then every opcode fetch has to be seen, wherever it is from */
    zx.snowing = m->snow && zx.contended[zx.cpu.i >> 5 & 7];
    for (unsigned s = 0; s < 8; s++) {
        const bool stops = zx.contended[s], seen = stops || zx.snowing || (m->even_m1 && zx.wr[s]);
        for (unsigned j = 0; j < 32; j++) {
            uint8_t *const at = zx.rd[s] + j * 256;
            zx_read_page[s * 32 + j] = stops ? NULL : at;
            zx_fetch_page[s * 32 + j] = seen ? NULL : at;
            zx_write_page[s * 32 + j] = !zx.wr[s] || stops || j * 256 < zx.watch[s] || (zx.ahead && !ahead_kept(at)) ? NULL : at;
        }
    }
    if (zx.profrom && !zx.wr[0]) zx_read_page[1] = zx_fetch_page[1] = NULL;
    if (zx.shadow) shadow_traps((void **)zx_fetch_page);
    if (zx.dos) memset(zx_fetch_page + 0x40, 0, 0xC0 * sizeof zx_fetch_page[0]);
    else if (zx.trdos && zx.basic_in) zx_fetch_page[0x3D] = NULL;
    for (int i = 0; i < zx.spies; i++) (zx.spy_fetch ? zx_fetch_page : zx_write_page)[zx.spy[i] >> 8] = NULL;
}

ZX_FAST void zx_page(uint8_t value)
{
    if (zx.locked) return;
    zx.p7ffd = value;
    /* a 1024's bit 5 is one of the bank, unless it is told to be a 128 */
    zx.locked = value & 0x20 && (zx.model->paging != PAGING_1024 || zx.eff7 & 4);
    zx_map();
}

/* the +3's lock holds this one too, a Scorpion's does not */
ZX_FAST void zx_page2(uint8_t value)
{
    if (zx.model->paging == PAGING_PLUS3) {
        if (zx.model->fdc && !zx.quiet) plus3_motor(value & 8);
        if (zx.locked) return;
    }
    zx.p1ffd = value;
    zx_map();
}

static void eff7(uint8_t value, int at)
{
    zx.eff7 = value;
    zx.locked = value & 4 && zx.p7ffd & 0x20;
    zx.fast = !(value & 0x10);
    zx_map();
    set_turbo(zx.fast, at);
}

/* ---- Ports ------------------------------------------------------------------ */

/* the SCLD looks at all of the address's low byte */
static inline bool ulas(uint16_t port)
{
    if (zx.model->paging != PAGING_TIMEX) return !(port & 1);
    port &= 0xFF;
    return port == 0xFE || port == 0xFF || port == 0xF4;
}

/*
 * An I/O cycle has 4 T-states. The ULA stops the CPU before the first if the port
 * looks like an address of contended memory; then once, before the second, if it
 * is the ULA's own, or if not before each of the rest. Returns when the CPU takes
 * or has given the byte: the start of the last one.
 */
ZX_FAST static int io(uint16_t port, int at)
{
    if (zx.turbo && zx.model->turbo_waits) zx.cpu.left--;
    if (zx.model->io_contended) {
        const bool high = zx.contended[port >> 13];
        if (high) wait(at);
        if (ulas(port)) wait(at + 1);
        else if (high) {
            wait(at + 1);
            wait(at + 2);
            wait(at + 3);
        }
    }
    return now(at + 3);
}

ZX_FAST static uint8_t keyboard(uint8_t rows)
{
    uint8_t v = 0x1F;
    for (int i = 0; i < 8; i++) if (!(rows >> i & 1)) v &= zx.keys[i];
    return v;
}

ZX_FAST static uint8_t in_fe(uint16_t port, int t)
{
    /* EAR reads back what the ULA itself drives there, unless a tape does; a +2A or +3 has nothing there */
    const uint8_t loud = zx.model->paging == PAGING_PLUS3 ? 0 : zx.issue2 ? 0x18 : 0x10;
    const int ear = zx.ear ? zx.ear(t) : (zx.fe & loud) != 0;
    return (uint8_t)(0xA0 | keyboard((uint8_t)(port >> 8)) | (ear ? 0x40 : 0));
}

/* a disk that has gone on cannot be undone */
static uint8_t beta_in(int t, uint8_t port) { return zx.quiet ? 0xFF : fdc_in(t, port); }

/* The yellow board decodes A0, A1, A2, A5, and A12 with A14 and A15; the Turbo+ neither A2 nor A12.
 * While TR-DOS is in, what has A1 = 1 is the disk's. */
static uint8_t in_scorpion(uint16_t port, int at, int t)
{
    const bool plus = zx.model->turbo_waits;
    const uint16_t low = port & (plus ? 0x23 : 0x27);

    if ((port & 3) == 3) {
        if (zx.dos) return beta_in(t, (uint8_t)port);
        if (low == (0x1F & (plus ? 0x23 : 0x27))) return (uint8_t)((zx.kempston & 0x1F) | (beta_in(t, 0xFF) & 0xC0));
        return low == (0xFF & (plus ? 0x23 : 0x27)) ? ula_attribute(t) : 0xFF;
    }
    if (low == (0xFE & (plus ? 0x23 : 0x27))) return zx.dos ? 0xFF : in_fe(port, t);
    if (low != (0xFD & (plus ? 0x23 : 0x27))) return 0xFF;
    if (port >> 14 == 3 && (plus || port & 0x1000)) return sound_ay_read(t);
    if (plus && port >> 14 < 2) {               /* a read of #7FFD is turbo, one of #1FFD the end of it */
        zx.fast = port >> 14 == 1;
        if (t >= zx.model->int_t) set_turbo(zx.fast, at + 3);
    }
    return 0xFF;
}

static uint8_t in_timex(uint16_t port, int t)
{
    switch (port & 0xFF) {
    case 0xFE: return in_fe(port, t);
    case 0xFF: return zx.dec;
    case 0xF4: return zx.hsr;
    case 0xF6:
        if (!zx.model->ay_hz) break;
        if (sound_ay_selected() == 14) {        /* its port A has the joysticks; A8 is the left one, 0 is on */
            const uint8_t k = zx.kempston;
            uint8_t v = sound_ay_reg(0, 7) & 0x40 ? sound_ay_reg(0, 14) : 0xFF;
            if (port & 0x100) v &= (uint8_t)~((k >> 3 & 1) | (k >> 1 & 2) | (k << 1 & 4) | (k << 3 & 8) | (k << 3 & 0x80));
            return v;
        }
        return sound_ay_read(t);
    default: break;
    }
    return !zx.model->ay_hz && !(port & 0x20) ? zx.kempston : 0xFF;
}

/* what reading a port does besides giving a byte: a recording has only the byte */
static uint8_t replayed(uint16_t port, int at, int t, uint8_t v)
{
    const zx_model_t *const m = zx.model;
    if (m->paging == PAGING_SCORPION) {
        if (m->turbo_waits && (port & 0x23) == 0x21 && port >> 14 < 2) {
            zx.fast = port >> 14 == 1;
            if (t >= m->int_t) set_turbo(zx.fast, at + 3);
        }
    } else if (m->paged && m->floating_bus && !(port & 0x8002) && port & 1 && port & 0xE0) {
        ula_run(t);
        zx_page(v);
    }
    return v;
}

ZX_FAST static uint8_t in(uint16_t port, int at)
{
    const zx_model_t *const m = zx.model;
    const int t = io(port, at);

    if (zx.replay) {
        if (zx.replay_n) { zx.replay_n--; return replayed(port, at, t, *zx.replay_in++); }
        zx.replay_over = true;
        return 0xFF;
    }
    if (zx.extras) {
        uint8_t v;
        if (extra_in(port, t, &v)) return v;
    }
    if (m->paging == PAGING_TIMEX) return in_timex(port, t);
    if (m->paging == PAGING_SCORPION) return in_scorpion(port, at, t);
    if (!(port & 1)) return in_fe(port, t);
    if (zx.dos && (port & 3) == 3) return beta_in(t, (uint8_t)port);
    if (m->paging == PAGING_PLUS3) {
        if (m->fdc && (port & 0xE002) == 0x2000) return zx.quiet ? 0xFF : port & 0x1000 ? plus3_in(t) : plus3_status(t);
        if ((port & 0x8002) == 0x8000) return sound_ay_read(t);
        if (!(port & 0xE0)) return zx.kempston;
        return (port & 0xF003) == 1 && !zx.locked ? ula_gate_array(t) : 0xFF;
    }
    if (m->paged && (port & 0xC002) == 0xC000) return sound_ay_read(t);
    if (!(port & 0xE0)) return zx.kempston;
    {
        const uint8_t v = ula_floating(t);
        /* the 128's paging port does not look whether it is read or written */
        if (m->paged && m->floating_bus && !(port & 0x8002)) {
            ula_run(t);
            zx_page(v);
        }
        return v;
    }
}

ZX_FAST uint8_t zx_in(uint16_t port, int at)
{
    const uint8_t v = in(port, at);
    if (zx.log && zx.log_n < zx.log_room) zx.log_in[zx.log_n++] = v;
    return v;
}

ZX_FAST static void out_fe(int t, uint8_t v)
{
    if (zx.trace) note(t, 4, (zx.fe ^ v) & 7 ? TRACE_BORDER : (zx.fe ^ v) & 0x18 ? TRACE_SOUND : TRACE_NONE);
    if ((zx.fe ^ v) & 7) ula_run(t + 1);
    if ((zx.fe ^ v) & 0x18) sound_fe(t, v);
    zx.fe = v;
}

static void out_scorpion(uint16_t port, uint8_t v, int t)
{
    const bool plus = zx.model->turbo_waits;
    const uint16_t low = port & (plus ? 0x23 : 0x27);

    if ((port & 3) == 3) {
        if (zx.dos && !zx.quiet) fdc_out(t, (uint8_t)port, v);
        return;
    }
    if (low == (0xFE & (plus ? 0x23 : 0x27))) {
        if (!zx.dos) out_fe(t, v);
        return;
    }
    if (low != (0xFD & (plus ? 0x23 : 0x27)) || (!plus && !(port & 0x1000))) return;
    switch (port >> 14) {
    case 0: zx_page2(v); break;
    case 1:
        if ((zx.p7ffd ^ v) & 8) ula_run(t + 1);
        zx_page(v);
        break;
    default: sound_ay_write(t, port, v); break;
    }
}

static void out_timex(uint16_t port, uint8_t v, int t)
{
    switch (port & 0xFF) {
    case 0xFE: out_fe(t, v); break;
    case 0xFF:
        if ((zx.dec ^ v) & 0x3F) ula_run(t + 1);
        zx.dec = v;
        zx.cpu.irq = t < zx.model->int_t && !(v & 0x40) ? Z80_IRQ(0xFF) : Z80_IRQ_NONE;
        zx_map();
        break;
    case 0xF4:
        zx.hsr = v;
        zx_map();
        break;
    case 0xF5: if (zx.model->ay_hz) sound_ay_write(t, 0xFFFD, v); break;
    case 0xF6: if (zx.model->ay_hz) sound_ay_write(t, 0xBFFD, v); break;
    default: break;
    }
}

ZX_FAST void zx_out(uint16_t port, uint8_t v, int at)
{
    const zx_model_t *const m = zx.model;
    int t;

    if (zx.turbo && m->turbo_waits) zx.cpu.left--;
    t = now(at + 1);
    if (m->io_contended) {                  /* WR goes low in the second T-state */
        const bool high = zx.contended[port >> 13], own = ulas(port);
        if (high) wait(at);
        if (own || high) wait(at + 1);
        t = now(at + 1);
        if (!own && high) {
            wait(at + 2);
            wait(at + 3);
        }
    }
    if (zx.extras && extra_out(port, v, t)) return;
    if (m->paging == PAGING_TIMEX) { out_timex(port, v, t); return; }
    if (m->paging == PAGING_SCORPION) { out_scorpion(port, v, t); return; }
    if (!(port & 1)) out_fe(t, v);
    if (zx.dos && (port & 3) == 3 && !zx.quiet) fdc_out(t, (uint8_t)port, v);
    if (m->paging == PAGING_1024 && (port & 0xF008) == 0xE000) {
        ula_run(t + 1);
        eff7(v, at + 1);
        return;
    }
    if (!m->paged) return;
    if (m->paging == PAGING_PLUS3 && !(port & 0xC002)) {
        if ((port & 0xF000) == 0x1000) zx_page2(v);
        else if (m->fdc && (port & 0xF000) == 0x3000 && !zx.quiet) plus3_out(t, v);
        return;
    }
    if (!(port & 0x8002)) {
        if ((zx.p7ffd ^ v) & 8) ula_run(t + 1);
        if (zx.trace) note(t, 4, TRACE_PAGE);
        zx_page(v);
    } else if ((port & 0x8002) == 0x8000) {
        if (zx.trace) note(t, 4, TRACE_SOUND);
        sound_ay_write(t, port, v);
    }
}

/* ---- Interrupts --------------------------------------------------------------- */

ZX_FAST void zx_iff(z80_t *z) { (void)z; }

static uint8_t acks;                    /* each of them moves R on, and is no opcode */

ZX_FAST int zx_accept(z80_t *z, uint16_t request)
{
    /* the NMOS Z80 gives LD A,I and LD A,R the state after the interrupt has
     * been taken: P/V is 0 in the F that the handler finds. q: the last
     * instruction has written F; a block instruction that repeats would too,
     * and is not to be taken for the LD in front of it. */
    const uint16_t pc = z->pc.w;
    if ((z->state & Z80_IFF1) && z->q && zx_peek((uint16_t)(pc - 2)) == 0xED
        && (zx_peek((uint16_t)(pc - 1)) & 0xF7) == 0x57
        && !(z->wz.w == (uint16_t)(pc + 1) && zx_peek(pc) == 0xED))
        z->af.lo &= (uint8_t)~Z80_PF;
    {
        const int spent = z80_core_accept(z, request);
        if (spent) acks++;
        return spent;
    }
}

/* ---- The frame ------------------------------------------------------------------ */

/* a line at a time: nothing tells of an LD I,A, so whether it snows is looked at here */
ZX_FAST static void run_to(int t)
{
    const bool can_snow = zx.model->snow, counts = zx.log || zx.replay, lines = can_snow || counts || zx.extras & EXTRA_GS;
    while (zx.t < t) {
        const int line = zx.t + zx.model->line_t;
        const uint8_t r = (uint8_t)(zx.cpu.r + zx.cpu.r_moved - acks);
        int over;
        zx.end = lines && line < t ? line : t;
        over = -z80_core_run(&zx.cpu, ((zx.end - zx.t) << zx.turbo) - zx.part);
        zx.t = zx.end + (over >> zx.turbo);
        zx.part = over & zx.turbo;
        /* a line has 112 at most: R's seven bits are enough */
        if (counts) zx.fetches += (uint8_t)(zx.cpu.r + zx.cpu.r_moved - acks - r) & 0x7Fu;
        if (lines && zx.t < (int)zx.frame_t) extra_time(zx.t);
        if (can_snow && zx.snowing != zx.contended[zx.cpu.i >> 5 & 7]) zx_map();
    }
}

/* between two instructions */
static void speed(bool turbo)
{
    if (zx.turbo == turbo) return;
    zx.turbo = turbo;
    zx.part = 0;
    zx_map();
}

ZX_FAST static void frame_end(void)
{
    ula_run((int)zx.frame_t);
    sound_frame_end();
    extra_time((int)zx.frame_t);
    zx.t -= (int)zx.frame_t;
    zx.bus_t -= (int)zx.frame_t;
    zx.frames++;
    if (!(zx.frames & 15)) zx.flash ^= 0xFF;
    ula_frame_start();
}

ZX_FAST void zx_frame(void)
{
    if (!(zx.dec & 0x40) && !(zx.cpu.irq & Z80_IRQ_NMI)) zx.cpu.irq = Z80_IRQ(0xFF);    /* an NMI goes first */
    if (zx.model->turbo_waits) speed(false);        /* the board drops it as long as INT is low */
    /* a warm ULA moves against the CPU's clock: INT is seen one T-state longer */
    run_to(zx.model->int_t + zx.late);
    zx.cpu.irq = Z80_IRQ_NONE;
    speed(zx.fast);
    run_to((int)zx.frame_t);
    frame_end();
}

/* the same frame, an instruction at a time (debug.c) */
static bool int_low;
void zx_part_begin(void)
{
    if (!(zx.dec & 0x40) && !(zx.cpu.irq & Z80_IRQ_NMI)) zx.cpu.irq = Z80_IRQ(0xFF);
    if (zx.model->turbo_waits) speed(false);
    int_low = true;
    zx.ones = 0;
}
bool zx_part_done(void) { return zx.t >= (int)zx.frame_t; }
void zx_part_one(void)
{
    if (int_low && zx.t >= zx.model->int_t + zx.late) {
        zx.cpu.irq = Z80_IRQ_NONE;
        speed(zx.fast);
        int_low = false;
    }
    run_to(zx.t + 1);
    zx.ones++;
}
void zx_part_end(void) { frame_end(); }

/* one instruction, or a prefix, or the interrupt; the fetches it took */
static unsigned one(void)
{
    const uint8_t r = zx.cpu.r;
    const uint16_t pc = zx.cpu.pc.w, irq = zx.cpu.irq;
    const bool sets_r = zx_peek(pc) == 0xED && zx_peek((uint16_t)(pc + 1)) == 0x4F && !(zx.cpu.state & Z80_HALTED);
    run_to(zx.t + 1);
    if (irq && !zx.cpu.irq) return 0;               /* the acknowledge is not counted */
    return sets_r ? 2 : (unsigned)(zx.cpu.r - r) & 0x7F;
}

void zx_frame_replay(unsigned fetches, int rule, int int_t)
{
    const int from = zx.t;
    unsigned n = 0;

    zx.cpu.irq = Z80_IRQ_NONE;
    zx.cpu.irq_once = 1;
    if (rule == INT_NOW && zx_peek((uint16_t)(zx.cpu.pc.w - 1)) == 0xFB) zx.cpu.state &= (uint8_t)~Z80_SHIELD;
    if (rule == INT_PULSE || rule == INT_OURS || ((rule == INT_GATE || rule == INT_NOW) && zx.cpu.state & Z80_IFF1)) zx.cpu.irq = Z80_IRQ(0xFF);
    while (n < fetches) {
        const bool shield = zx.cpu.state & Z80_SHIELD;
        n += one();
        if (zx.cpu.irq && (rule == INT_OURS ? zx.t >= int_t + zx.late : rule == INT_PULSE ? zx.t - from >= int_t : !shield)) zx.cpu.irq = Z80_IRQ_NONE;
    }
    zx.cpu.irq = Z80_IRQ_NONE;
    zx.cpu.irq_once = 0;
    if (zx.t < (int)zx.frame_t) zx.t = (int)zx.frame_t;     /* its machine's frame was shorter */
    frame_end();
}

void zx_set_late(bool late)
{
    zx.late = late && zx.model->io_contended;       /* the gate array and the clones have one timing */
    ula_frame_start();
}

void zx_reset(void)
{
    z80_core_reset(&zx.cpu);
    zx.p7ffd = zx.p1ffd = zx.eff7 = zx.dec = zx.hsr = zx.plane = 0;
    zx.locked = zx.fast = false;
    zx.turbo = zx.part = 0;
    zx.cpu.i = 0;
    zx.fe = 7;
    zx.t = 0;
    zx.dos = false;
    shadow_reset();
    extra_reset();
    fdc_reset();
    if (zx.model->fdc) plus3_reset();
    sound_reset();
    zx_map();
    ula_frame_start();
}

bool zx_button(void)
{
    return zx.shadow == SHADOW_DIVMMC || zx.shadow == SHADOW_MULTIFACE || zx.model->paging == PAGING_SCORPION || zx.trdos;
}

void zx_nmi(void)
{
    if (!zx_button()) return;           /* the ROM's own answer to it is a reset, by a mistake in it */
    if (zx.shadow == SHADOW_DIVMMC || zx.shadow == SHADOW_MULTIFACE) shadow_button();
    else if (zx.model->paging == PAGING_SCORPION) zx_page2(zx.p1ffd | 2);       /* its service ROM */
    else if (zx.trdos && !zx.dos) {                 /* a Beta Disk's "magic" one: TR-DOS has an answer to it */
        zx.dos = true;
        zx_map();
    }
    zx.cpu.irq = Z80_IRQ_NMI;
}

void zx_trdos(const uint8_t *rom)
{
    /* a Scorpion has its own */
    zx.trdos = zx.model->paging == PAGING_SCORPION ? zx.rom + 3 * 16384 : rom;
    zx.dos = false;
    zx_map();
}

void zx_trdos_boot(void)
{
    zx_reset();
    if (!zx.trdos) return;
    if (zx.model->paging == PAGING_SCORPION) {
        /* its TR-DOS calls the service ROM, and that has its variables in bank 8 from the reset on */
        memset(zx.keys, 0x1F, sizeof zx.keys);
        for (int i = 0; i < 100; i++) zx_frame();
        z80_core_reset(&zx.cpu);
        zx.p1ffd = 0;
    }
    zx.p7ffd = zx.model->paged ? 0x10 : 0;
    zx.dos = true;
    zx_map();
}

void zx_init(int model, const uint8_t *rom)
{
    static zx_model_t in_sram;
    const zx_model_t *const m = &in_sram;
    uint8_t *const fb = zx.fb;

    in_sram = zx_models[model];
    memset(&zx, 0, sizeof zx);
    zx.fb = fb;
    zx.model = m;
    zx.rom = rom;
    zx.late = m->late;
    zx.frame_t = (uint32_t)m->line_t * m->lines;
    for (int i = 0; i < m->contend_n; i++) zx.delay[i] = m->pattern[i & 7];
    memset(zx.keys, 0x1F, sizeof zx.keys);
    memset(zx_ram, 0, sizeof zx_ram);
    if (zx_more && m->ram_banks > 8) memset(zx_more, 0, (m->ram_banks - 8u) * 16384);
    if (m->paging == PAGING_SCORPION) zx.trdos = rom + 3 * 16384;
    zx_reset();
}
