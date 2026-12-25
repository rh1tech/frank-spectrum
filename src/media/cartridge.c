/*
 * frank-spectrum: a Timex cartridge, DCK
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Blocks of 9 bytes and what they announce: a bank (0: the DOCK), then for each 8 KB
 * of the address space bit 1: it is in the file; bit 0: it can be written to.
 */
#include <string.h>
#include "cartridge.h"
#include "disk.h"
#include "zx.h"

bool cartridge_insert(uint8_t *data, size_t size)
{
    for (size_t at = 0; at + 9 <= size;) {
        const uint8_t *const head = data + at;
        uint8_t *dock[8] = { 0 }, writable = 0;
        bool any = false;

        at += 9;
        for (int i = 0; i < 8; i++) {
            if (head[1 + i] & 2) {
                if (size - at < 8192) return false;
                dock[i] = data + at;
                at += 8192;
            } else if (head[1 + i] & 1 && !head[0]) {
                if (!(dock[i] = disk_malloc(8192))) return false;
                memset(dock[i], 0, 8192);
            }
            if (head[1 + i] & 1) writable |= (uint8_t)(1 << i);
            any |= dock[i] != NULL;
        }
        if (head[0] || !any) continue;
        memcpy(zx.dock, dock, sizeof dock);
        zx.dock_ram = writable;
        zx_reset();
        return true;
    }
    return false;
}
