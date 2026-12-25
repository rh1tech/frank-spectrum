/*
 * frank-spectrum: ZIP files: every entry of the ones given, against its checksum
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zip.h"

int main(int argc, char **argv)
{
    int bad = 0, entries = 0;
    for (int i = 1; i < argc; i++) {
        FILE *const f = fopen(argv[i], "rb");
        zip_entry_t e;
        uint32_t pos = 0;
        size_t size;
        uint8_t *d;
        int here = 0;
        if (!f) return 1;
        fseek(f, 0, SEEK_END);
        size = (size_t)ftell(f);
        rewind(f);
        d = malloc(size);
        if (fread(d, 1, size, f) != size) return 1;
        fclose(f);
        while (zip_next(d, size, &pos, &e)) {
            uint8_t *const to = malloc(e.size + 1);
            here++;
            if (!zip_unpack(d, size, &e, to)) { bad++; printf("FAIL: %s: %s\n", argv[i], e.name); }
            free(to);
        }
        if (!here) { bad++; printf("FAIL: %s: nothing in it\n", argv[i]); }
        entries += here;
        /* a broken one must only be refused */
        srand(1);
        for (int k = 0; k < 200; k++) {
            const size_t at = (size_t)rand() % size;
            const uint8_t was = d[at];
            d[at] ^= (uint8_t)(1 + rand() % 255);
            for (pos = 0; zip_next(d, size, &pos, &e);) if (e.size < 1u << 22) { uint8_t *const to = malloc(e.size + 1); zip_unpack(d, size, &e, to); free(to); }
            d[at] = was;
        }
        free(d);
    }
    printf("%s: %d entries, %d wrong\n", bad || !entries ? "FAIL" : "PASS", entries, bad);
    return bad || !entries;
}
