/*
 * frank-spectrum: the disks in a +3's drives, 0 and 1
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_PLUS3DISK_H
#define FRANK_PLUS3DISK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* DSK or EDSK; the data is copied, by disk_malloc() */
bool plus3_insert(int drive, const uint8_t *data, size_t size);
bool plus3_blank(int drive);                /* formatted for +3DOS: 40 tracks, 173 KB */
void plus3_eject(int drive);
/* the image as it is now; NULL: the drive is empty */
const uint8_t *plus3_image(int drive, size_t *size, bool *changed);
void plus3_saved(int drive);                /* it is not changed any more */

#endif
