/*
 * frank-spectrum: the models' numbers
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * docs/ACCURACY.md says where each comes from and which test holds it in place.
 */
#include "zx.h"

#define FERRANTI { 6, 5, 4, 3, 2, 1, 0, 0 }
#define AMSTRAD  { 1, 0, 7, 6, 5, 4, 3, 2 }

#define PENTAGON .cpu_hz = 3500000, .ay_hz = 1750000, .line_t = 224, .lines = 320, .int_t = 32, \
        .fetch_t = 17985, .paper_t = 17988, .border_step = 1, .single = true, .paged = true, .rom_k = 32, .basic = 1
#define GATE_ARRAY .cpu_hz = 3546900, .ay_hz = 1773450, .line_t = 228, .lines = 311, .int_t = 32, \
        .fetch_t = 14367, .paper_t = 14369, .border_step = 4, .contend_t = 14361, .contend_n = 129, .pattern = AMSTRAD, \
        .banks = 0xF0, .paging = PAGING_PLUS3, .paged = true, .ram_banks = 8, .rom_k = 64, .basic = 3
#define SCORPION .cpu_hz = 3500000, .ay_hz = 1750000, .line_t = 224, .int_t = 32, \
        .fetch_t = 14336, .paper_t = 14340, .border_step = 4, .single = true, .paging = PAGING_SCORPION, .paged = true, \
        .ram_banks = 16, .rom_k = 64, .basic = 1
#define TIMEX .cpu_hz = 3500000, .line_t = 224, .lines = 312, .int_t = 32, \
        .fetch_t = 14323, .paper_t = 14325, .border_step = 4, .contend_t = 14320, .contend_n = 128, .pattern = FERRANTI, \
        .banks = 1 << 5, .io_contended = true, .paging = PAGING_TIMEX, .ram_banks = 8

const zx_model_t zx_models[ZX_MODELS] = {
    [ZX_48] = {
        .id = "48", .name = "ZX Spectrum 48K", .cpu_hz = 3500000, .line_t = 224, .lines = 312, .int_t = 32,
        .fetch_t = 14338, .paper_t = 14340, .border_step = 4,
        .contend_t = 14335, .contend_n = 128, .pattern = FERRANTI, .banks = 1 << 5,
        .io_contended = true, .floating_bus = true, .snow = true, .ram_banks = 8, .rom_k = 16,
    },
    [ZX_128] = {
        .id = "128", .name = "ZX Spectrum 128K", .cpu_hz = 3546900, .ay_hz = 1773450, .line_t = 228, .lines = 311,
        .int_t = 36, .fetch_t = 14364, .paper_t = 14366, .border_step = 4,
        .contend_t = 14361, .contend_n = 128, .pattern = FERRANTI, .banks = 0xAA,
        .io_contended = true, .floating_bus = true, .snow = true, .paging = PAGING_128, .paged = true,
        .ram_banks = 8, .rom_k = 32, .basic = 1,
    },
    [ZX_PLUS2] = {
        .id = "plus2", .name = "ZX Spectrum +2", .cpu_hz = 3546900, .ay_hz = 1773450, .line_t = 228, .lines = 311,
        .int_t = 36, .fetch_t = 14364, .paper_t = 14366, .border_step = 4,
        .contend_t = 14361, .contend_n = 128, .pattern = FERRANTI, .banks = 0xAA,
        .io_contended = true, .floating_bus = true, .late = true, .snow = true, .paging = PAGING_128, .paged = true,
        .ram_banks = 8, .rom_k = 32, .basic = 1,
    },
    [ZX_PLUS2A] = { .id = "plus2a", .name = "ZX Spectrum +2A", GATE_ARRAY },
    [ZX_PLUS3] = { .id = "plus3", .name = "ZX Spectrum +3", GATE_ARRAY, .fdc = true },
    [ZX_PENTAGON] = { .id = "pentagon", .name = "Pentagon 128", PENTAGON, .paging = PAGING_128, .ram_banks = 8 },
    [ZX_PENTAGON512] = { .id = "pentagon512", .name = "Pentagon 512", PENTAGON, .paging = PAGING_512, .ram_banks = 32 },
    [ZX_PENTAGON1024] = { .id = "pentagon1024", .name = "Pentagon 1024SL", PENTAGON, .paging = PAGING_1024, .ram_banks = 64 },
    [ZX_SCORPION] = { .id = "scorpion", .name = "Scorpion ZS 256", SCORPION, .lines = 312, .even_m1 = true },
    [ZX_SCORPIONTP] = { .id = "scorpiontp", .name = "Scorpion ZS 256 Turbo+", SCORPION, .lines = 316, .turbo_waits = true },
    [ZX_TC2048] = { .id = "tc2048", .name = "Timex TC2048", TIMEX, .rom_k = 16 },
    [ZX_TC2068] = { .id = "tc2068", .name = "Timex TC2068", TIMEX, .rom_k = 24, .ay_hz = 1750000 },
};
