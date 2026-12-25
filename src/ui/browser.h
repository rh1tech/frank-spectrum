/*
 * frank-spectrum — the file browser: the card's folders, tapes, snapshots and
 * disks; the chosen one as a Spectrum would show it beside the list.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "remote.h"

typedef enum { BROWSER_LOAD, BROWSER_MOUNT, BROWSER_BACK, BROWSER_MENU } browser_result_t;

/* what is on the internet: paths of remote.h, "net:" and on */
typedef struct {
    bool (*list)(const char *path, remote_each_t each, void *ctx);
    uint8_t *(*get)(const char *path, const char *from, uint32_t *size);
    const char *(*why)(void);           /* it did not work */
    void (*fast)(bool on);              /* on before it is used, off when the browser goes */
} browser_net_t;

typedef struct {
    const char *board, *version;
    char *dir;                 /* the folder shown first, and the one left in */
    size_t dir_size;
    const char *last;          /* the file chosen last (its path), or NULL */
    const char *(*where)(const char *path);   /* "In drive A", if that file is in the machine; or NULL */
    const browser_net_t *net;  /* NULL: no Internet at the card's root */
    int *drive;                /* where BROWSER_MOUNT puts a disk: 0 to 3 */
} browser_ctx_t;

/* Faded in, until a file is chosen (BROWSER_LOAD: load and run; BROWSER_MOUNT:
 * a tape or disk inserted only), B (back to the machine) or the menu is asked
 * for; faded out. The file's path in path. */
/* For whoever waits in net's functions: shows that it goes on; false: B was pressed. And how far it is. */
bool browser_wait(void);
void browser_progress(uint32_t done, uint32_t all);

browser_result_t browser_run(const browser_ctx_t *c, char *path, size_t n);
