/*
 * frank-spectrum: the microdrives behind an Interface 1; their cartridges are MDR files
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_MICRODRIVE_H
#define FRANK_MICRODRIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { MICRODRIVES = 8, MDR_SECTOR = 543, MDR_SECTORS = 254, MDR_SIZE = MDR_SECTOR * MDR_SECTORS + 1 };
/* data: a file, copied; NULL: a new cartridge, for FORMAT */
bool mdr_insert(int drive, const uint8_t *data, size_t size);
void mdr_eject(int drive);
bool mdr_there(int drive);
bool mdr_changed(int drive);                    /* since it was put in or saved */
const uint8_t *mdr_data(int drive, size_t *size);   /* the file, as it would be now */
void mdr_saved(int drive);

#endif
