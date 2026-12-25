/*
 * frank-spectrum — the file browser's picture: the card's folder on the left, the
 * chosen file on the right as a Spectrum would show it (zxinfo.h).
 *
 *   header   0..51     the logo, the board and version
 *   list     24..263   path, rows
 *   detail   296..615  a Spectrum's screen 256x192 in its border, under it the
 *                      file's name, what it is and its facts
 *   footer   428..479  the buttons
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "zxinfo.h"

#define BV_HEADER_H 52
#define BV_LOGO_X 24        /* the logo's left edge: the screens' titles start there too */
#define BV_FOOTER_Y 428
#define BV_LIST_X 24
#define BV_LIST_W 240
#define BV_LIST_Y 92        /* the first row */
#define BV_ROW_H 26
#define BV_ROWS 12
#define BV_DETAIL_X 296
#define BV_DETAIL_W 320     /* the screen in its border */
#define BV_DETAIL_Y 68
#define BV_DETAIL_H 224
#define BV_SCREEN_X (BV_DETAIL_X + 32)
#define BV_SCREEN_Y (BV_DETAIL_Y + 16)

typedef enum { BV_UP, BV_DIR, BV_FILE } bv_kind_t;

typedef struct {
    const char *name;
    bv_kind_t kind;
    uint32_t size;
    const char *file;               /* what it is called as a file, which tells its kind */
} bv_entry_t;

typedef struct {
    const char *path;               /* shown above the list */
    const bv_entry_t *(*entry)(int i, void *ctx);
    void *ctx;
    int count, sel, top;            /* top: the first row shown */
    const zxinfo_t *info;          /* the chosen file's, or NULL */
    const char *where;              /* "In drive A": the chosen file is in the machine; or NULL */
    int drive;                      /* where "insert only" puts a disk: 0 is A */
    const char *note;               /* the footer's line instead of the position */
    bool at_root;                   /* B leaves for the machine here, else goes up a folder */
} bv_t;

/* A file name as a title: no extension, no trailing (...) or [...] tags */
void bv_clean_name(const char *file, char *out, int n);

/* The header, footer and empty panels, into the current target */
void bv_draw_page(const char *board, const char *version);
/* The logo, at its place in the header (the other screens' too) */
void bv_draw_logo(void);
/* The list (path, rows, scroll bar) */
void bv_draw_list(const bv_t *v);
/* The detail column; its text at the current text_level_max (a fade), the
 * Spectrum's screen in the colours ART_BASE + 0..15 (the browser fades them) */
void bv_draw_detail(const bv_t *v, int level);
/* The footer's buttons for the chosen entry */
void bv_draw_footer(const bv_t *v);
/* One row of the list, at screen y, chosen or not */
void bv_draw_row(const bv_t *v, int i, int y, bool chosen);
/* The rectangles they own: for ui_back_restore / ui_present_rect */
#define BV_LIST_RECT BV_LIST_X - 8, BV_HEADER_H + 4, BV_LIST_W + 20, BV_FOOTER_Y - BV_HEADER_H - 8
#define BV_DETAIL_RECT BV_DETAIL_X - 24, BV_HEADER_H + 4, 640 - BV_DETAIL_X + 24, BV_FOOTER_Y - BV_HEADER_H - 8
#define BV_FOOTER_RECT 0, BV_FOOTER_Y + 1, 640, 480 - BV_FOOTER_Y - 1
