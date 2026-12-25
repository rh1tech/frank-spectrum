/*
 * frank-spectrum: the sound chips that are borrowed (see chips.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <new>
#include "OpnFm.h"
#include "SAASound.h"
#include "chips.h"

namespace {
SAASound *saa;
OpnFm *fm[2];
bool fm_dac;
enum { FM_LOUD = 8 };                    /* eighths: one voice of it is as loud as one of an AY */
int32_t dc[2];

int16_t add(int a, int b)
{
    a += b;
    return static_cast<int16_t>(a > 32767 ? 32767 : a < -32768 ? -32768 : a);
}
}

bool chips_saa(void)
{
    if (saa) return true;
    SAASound *const s = new (std::nothrow) SAASound;
    if (!s) return false;
    s->set_clock(static_cast<int>(8000000LL * 31250 / 44100));      /* it counts in 31250ths of a second */
    __atomic_store_n(&saa, s, __ATOMIC_RELEASE);
    return true;
}

bool chips_fm(void)
{
    if (fm[1]) return true;
    for (int i = 0; i < 2; i++) {
        OpnFm *const f = new (std::nothrow) OpnFm;
        if (!f || !OpnFm::tablesReady()) { delete f; return false; }
        f->setRates(TSFM_YM2203_CLOCK, 44100);
        f->reset();
        __atomic_store_n(&fm[i], f, __ATOMIC_RELEASE);
    }
    return true;
}

bool chips_any(void) { return saa || fm[1]; }
void chips_fm_on(bool on) { fm_dac = on; }
void chips_saa_write(bool address, uint8_t v) { if (saa) { if (address) saa->selectRegister(v); else saa->setRegisterData(v); } }
void chips_fm_write(int n, bool address, uint8_t v) { if (fm[n]) { if (address) fm[n]->writeAddr(v); else fm[n]->writeData(v); } }

void chips_reset(void)
{
    if (saa) saa->reset();
    for (auto f : fm) if (f) f->reset();
    fm_dac = false;
}

void chips_add(int16_t *out, int n)
{
    int16_t tones[SAA_SAMPLES];
    while (n > 0) {
        const int part = n < SAA_SAMPLES ? n : SAA_SAMPLES;
        if (fm[1]) {
            for (int i = 0; i < part; i++) tones[i] = 0;
            fm[0]->gen(tones, part, 0);
            fm[1]->gen(tones, part, 0);
            if (fm_dac) for (int i = 0; i < part * 2; i++) out[i] = add(out[i], tones[i / 2] * FM_LOUD / 8);
        }
        if (saa) {
            saa->gen_sound(part, 0);
            for (int i = 0; i < part * 2; i++) {        /* it is above 0 always: as behind a capacitor */
                int v = (i & 1 ? saa->SamplebufSAA_R : saa->SamplebufSAA_L)[i / 2] * 60;
                dc[i & 1] += (v * 1024 - dc[i & 1]) >> 10;
                v -= dc[i & 1] >> 10;
                out[i] = add(out[i], v);
            }
        }
        out += part * 2;
        n -= part;
    }
}
