/*
 * frank-spectrum — the file browser's picture (see browser_view.h)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "browser_view.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "ui_core.h"

/* ---- pixel icons: one character a pixel, '.' clear ---- */

typedef struct {
    int w, h;
    const char *const *rows;
} icon_t;

static const char *const folder_rows[] = {
    "DDDDD.........",
    "DFFFFD........",
    "DDDDDDDDDDDDDD",
    "DFFFFFFFFFFFFD",
    "DFFFFFFFFFFFFD",
    "DFFFFFFFFFFFFD",
    "DFFFFFFFFFFFFD",
    "DFFFFFFFFFFFFD",
    "DDDDDDDDDDDDDD",
};
/* a 5.25" floppy: the jacket, its hub hole, the head slot, the label */
static const char *const disk_rows[] = {
    "KKKKKKKKKKKK",
    "KWWWWWWWWKKK",
    "KWWWWWWWWKKK",
    "KKKKKKKKKKKK",
    "KKKKMMMKKKKK",
    "KKKM...MKKKK",
    "KKKM...MKKKK",
    "KKKKMMMKKKKK",
    "KKKKKKKKKKKK",
    "KKKKKMMKKKKK",
    "KKKKKMMKKKKK",
    "KKKKKKKKKKKK",
};
/* a 3" or 3.5" disk: the shutter, the label */
static const char *const disk35_rows[] = {
    "KKKKKKKKKKK.",
    "KKKMMMMMKKKK",
    "KKKMMKMMKKKK",
    "KKKMMMMMKKKK",
    "KKKKKKKKKKKK",
    "KWWWWWWWWWWK",
    "KWWWWWWWWWWK",
    "KWWWWWWWWWWK",
    "KWWWWWWWWWWK",
    "KKKKKKKKKKKK",
};
/* a cartridge: the shell, the label, the edge connector */
static const char *const cart_rows[] = {
    "MMMMMMMMMMMM",
    "MWWWWWWWWWWM",
    "MWRRRRRRRRWM",
    "MWWWWWWWWWWM",
    "MWWWWWWWWWWM",
    "MMMMMMMMMMMM",
    ".MMMMMMMMMM.",
    ".MFMFMFMFMM.",
};
/* a snapshot: a television */
static const char *const snap_rows[] = {
    "MMMMMMMMMMMM",
    "MKKKKKKKKKKM",
    "MKRRYYGGCCKM",
    "MKRRYYGGCCKM",
    "MKRRYYGGCCKM",
    "MKKKKKKKKKKM",
    "MMMMMMMMMMMM",
    "....MMMM....",
    "..MMMMMMMM..",
};
/* a cassette: the label, its two reels */
static const char *const tape_rows[] = {
    "MMMMMMMMMMMMMM",
    "MWWWWWWWWWWWWM",
    "MWRRYYGGCCWWWM",
    "MKKKKKKKKKKKKM",
    "MKKWWKKKKWWKKM",
    "MKKWWKKKKWWKKM",
    "MKKKKKKKKKKKKM",
    "MMMKKKKKKKKMMM",
    "MMMMMMMMMMMMMM",
};
static const char *const note_rows[] = {
    "..CCCCCC",
    "..CCCCCC",
    "..C....C",
    "..C....C",
    "..C....C",
    "..C....C",
    ".CC...CC",
    "CCC..CCC",
    "CCC..CCC",
    ".C....C.",
};
static const char *const up_rows[] = {
    "...##...",
    "..####..",
    ".######.",
    "##.##.##",
    "...##...",
    "...##...",
    "...#####",
    "...#####",
};
static const icon_t icon_folder = {14, 9, folder_rows};
static const icon_t icon_disk = {12, 12, disk_rows};
static const icon_t icon_disk35 = {12, 10, disk35_rows};
static const icon_t icon_cart = {12, 8, cart_rows};
static const icon_t icon_snap = {12, 9, snap_rows};
static const icon_t icon_tape = {14, 9, tape_rows};
static const icon_t icon_note = {8, 10, note_rows};
static const icon_t icon_up = {8, 8, up_rows};

static uint8_t icon_colour(char c) {
    switch (c) {
    case 'W': return C_WHITE;
    case 'M': return C_GREY_MID;
    case 'K': return C_GREY_DARK;
    case 'R': return C_STRIPE;
    case 'Y': return C_STRIPE + 1;
    case 'G': return C_STRIPE + 2;
    case 'C': return C_STRIPE + 3;
    case 'F': return C_GOLD;
    case 'D': return C_GOLD_DARK;
    case '#': return C_GREY;
    default: return C_GREY;
    }
}

static void draw_icon(const icon_t *ic, int x, int y) {
    for (int j = 0; j < ic->h; j++)
        for (int i = 0; i < ic->w; i++) {
            const char c = ic->rows[j][i];
            if (c != '.') gfx_fill(x + i, y + j, 1, 1, icon_colour(c));
        }
}

void bv_clean_name(const char *file, char *out, int n) {
    snprintf(out, (size_t)n, "%s", file);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
    for (;;) {
        int l = (int)strlen(out);
        while (l > 0 && out[l - 1] == ' ') out[--l] = 0;
        if (l < 3 || (out[l - 1] != ')' && out[l - 1] != ']')) break;
        const char open = out[l - 1] == ')' ? '(' : '[';
        char *o = strrchr(out, open);
        if (!o || o == out) break;
        *o = 0;
    }
    for (char *p = out; *p; p++)
        if (*p == '_') *p = ' ';
    if (!out[0]) snprintf(out, (size_t)n, "%s", file);
}

/* ---- the page ---- */

/* FRANK SPECTRUM in the Spectrum's letters, the case's stripes beside them */
void bv_draw_logo(void) {
    int x = pix_draw(BV_LOGO_X, 14, "FRANK", 3, RAMP_CHROME + 15, NULL, C_BLACK, true);
    x = pix_draw(x + 12, 14, "SPECTRUM", 3, RAMP_CHROME + 15, NULL, C_BLACK, true);
    theme_draw_stripes(x + 12, 0, 9, BV_HEADER_H, 20);
}

void bv_draw_page(const char *board, const char *version) {
    gfx_fill(0, 0, GFX_W, BV_HEADER_H, C_BAR);
    gfx_fill(0, BV_HEADER_H, GFX_W, BV_FOOTER_Y - BV_HEADER_H, C_BG);
    gfx_fill(0, BV_FOOTER_Y, GFX_W, GFX_H - BV_FOOTER_Y, C_BAR);
    bv_draw_logo();
    char right[48];
    snprintf(right, sizeof right, "%s  \xC2\xB7  v%s", board, version);
    text_level_max(12);
    text_draw(&font_small, GFX_W - 24 - text_width(&font_small, right, -1), 31, right, RAMP_CHROME);
    text_level_max(15);
}

/* ---- the list ---- */

static void size_text(char *buf, size_t n, uint32_t size) {
    if (size >= 1024 * 1024)
        snprintf(buf, n, "%lu.%lu MB", (unsigned long)(size >> 20), (unsigned long)((size >> 10) % 1024 * 10 / 1024));
    else
        snprintf(buf, n, "%lu KB", (unsigned long)((size + 1023) >> 10));
}

static const icon_t *file_icon(const char *name) {
    switch (zxinfo_kind(name)) {
    case ZXF_TRD:
    case ZXF_SCL:
    case ZXF_FDI:
    case ZXF_UDI: return &icon_disk;
    case ZXF_DSK: return &icon_disk35;
    case ZXF_DCK: return &icon_cart;
    case ZXF_TAP: return &icon_tape;
    case ZXF_AY: return &icon_note;
    default: return &icon_snap;
    }
}

void bv_draw_row(const bv_t *v, int i, int y, bool chosen) {
    const bv_entry_t *e = v->entry(i, v->ctx);
    const int x = BV_LIST_X;
    uint8_t text_ramp = RAMP_TEXT, dim_ramp = RAMP_MUTED;
    if (chosen) {
        gfx_round_rect(x - 8, y, BV_LIST_W + 16, BV_ROW_H - 2, 4, RAMP_ACCENT);
        text_ramp = dim_ramp = RAMP_ONSEL;
    }
    const icon_t *ic = e->kind == BV_DIR ? &icon_folder : e->kind == BV_UP ? &icon_up : file_icon(e->file);
    draw_icon(ic, x + (14 - ic->w) / 2, y + (BV_ROW_H - 2 - ic->h) / 2);
    const int name_x = x + 22;
    int name_w = BV_LIST_W - 22;
    const bool named = e->kind != BV_UP && e->file && e->file != e->name;      /* an archive's name for it: no file's */
    if (e->kind == BV_FILE && !text_is_crisp() && (e->size || !named)) {   /* composite: the name, all the width */
        char s[16];
        size_text(s, sizeof s, e->size);
        const int sw = text_width(&font_small, s, -1);
        text_level_max(chosen ? 12 : 15);
        text_draw(&font_small, x + BV_LIST_W - sw, y + 16, s, dim_ramp);
        text_level_max(15);
        name_w -= sw + 10;
    }
    if (e->kind == BV_FILE) {
        char n[256];
        snprintf(n, sizeof n, "%s", e->name);
        char *dot = strrchr(n, '.');
        if (dot && dot != n && !named) *dot = 0;
        text_draw_fit(&font_body, name_x, y + 17, name_w, n, text_ramp);
    } else {
        text_draw_fit(&font_bold, name_x, y + 17, name_w, e->kind == BV_UP ? ".." : e->name, text_ramp);
    }
}

void bv_draw_list(const bv_t *v) {
    char count[24];
    snprintf(count, sizeof count, "%d", v->count);
    const int cw = text_width(&font_small, count, -1);
    text_draw(&font_small, BV_LIST_X + BV_LIST_W - cw, 80, count, RAMP_MUTED);
    text_draw_fit(&font_small, BV_LIST_X, 80, BV_LIST_W - cw - 20, v->path, RAMP_ACCENT);
    for (int r = 0; r < BV_ROWS && v->top + r < v->count; r++) {
        const int i = v->top + r;
        bv_draw_row(v, i, BV_LIST_Y + r * BV_ROW_H, i == v->sel);
    }
    const int tx = BV_LIST_X + BV_LIST_W + 12;
    if (v->count <= BV_ROWS) {
        gfx_fill(tx, BV_HEADER_H + 16, 1, BV_FOOTER_Y - BV_HEADER_H - 32, C_DIVIDER);
    } else {
        const int ty = BV_LIST_Y, th = BV_ROWS * BV_ROW_H - 2;
        gfx_fill(tx, ty, 2, th, C_DIVIDER);
        int h = th * BV_ROWS / v->count;
        if (h < 16) h = 16;
        gfx_fill(tx, ty + (th - h) * v->top / (v->count - BV_ROWS), 2, h, C_GREY_MID);
    }
    if (v->count == 0)
        text_draw_wrap(&font_body, BV_LIST_X, BV_LIST_Y + 17, BV_LIST_W, 20, 3,
                       "No tapes, snapshots or disks here (.tap .sna .z80 .trd .scl .fdi .udi .dsk .dck .ay)", RAMP_MUTED, true);
}

/* ---- the detail ---- */

/* the screen as it is in a Spectrum's memory */
static void draw_screen(const uint8_t *scr) {
    for (int y = 0; y < 192; y++) {
        const uint8_t *bits = scr + ((y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2), *at = scr + 6144 + y / 8 * 32;
        uint8_t *d = gfx_target_buf() + (BV_SCREEN_Y + y) * GFX_W + BV_SCREEN_X;
        for (int c = 0; c < 32; c++, d += 8) {
            const int bright = at[c] >> 3 & 8;
            const uint8_t ink = (uint8_t)(ART_BASE + (at[c] & 7) + bright), paper = (uint8_t)(ART_BASE + (at[c] >> 3 & 7) + bright);
            for (int i = 0; i < 8; i++) d[i] = bits[c] & (0x80 >> i) ? ink : paper;
        }
    }
}

void bv_draw_detail(const bv_t *v, int level) {
    const bv_entry_t *e = v->count ? v->entry(v->sel, v->ctx) : NULL;
    const int x = BV_DETAIL_X;
    /* the television, always there */
    gfx_fill(x - 1, BV_DETAIL_Y - 1, BV_DETAIL_W + 2, BV_DETAIL_H + 2, C_DIVIDER);
    if (!e || e->kind != BV_FILE || !v->info || level < 1) {
        gfx_fill(x, BV_DETAIL_Y, BV_DETAIL_W, BV_DETAIL_H, C_BLACK);
        if (e && level > 0 && e->kind != BV_UP && e->file && e->file != e->name) {     /* on the internet: all of its name */
            const int y = BV_DETAIL_Y + BV_DETAIL_H + 32;
            const int n = text_draw_wrap(&font_head, x, y, BV_DETAIL_W, 26, 3, e->name, RAMP_TEXT, true);
            text_draw_fit(&font_small, x, y + (n - 1) * 26 + 24, BV_DETAIL_W, e->file, RAMP_MUTED);
        }
        return;
    }
    const zxinfo_t *in = v->info;
    gfx_fill(x, BV_DETAIL_Y, BV_DETAIL_W, BV_DETAIL_H, (uint8_t)(ART_BASE + in->border));
    draw_screen(in->screen);

    /* under it: the title, what it is, the facts */
    char clean[128];
    bv_clean_name(e->name, clean, sizeof clean);
    int y = BV_DETAIL_Y + BV_DETAIL_H + 32;
    const int lines = text_draw_wrap(&font_head, x, y, BV_DETAIL_W, 26, 2, clean, RAMP_TEXT, true);
    y += (lines - 1) * 26 + 24;
    if (in->what[0]) {
        char buf[96];
        size_t l = (size_t)snprintf(buf, sizeof buf, "%s", in->what);
        if (in->title[0] && strcasecmp(in->title, clean))
            snprintf(buf + l, sizeof buf - l, "  \xC2\xB7  \xE2\x80\x9C%s\xE2\x80\x9D", in->title);
        text_draw_fit(&font_bold, x, y, BV_DETAIL_W, buf, RAMP_ACCENT);
        y += 20;
    }
    if (in->detail[0]) {
        text_draw_fit(&font_small, x, y, BV_DETAIL_W, in->detail, RAMP_MUTED);
        y += 20;
    }
    if (v->where) text_draw(&font_small, x, y, v->where, RAMP_ACCENT);
}

/* ---- the footer ---- */

void bv_draw_footer(const bv_t *v) {
    const int y = BV_FOOTER_Y + 13;
    const bv_entry_t *e = v->count ? v->entry(v->sel, v->ctx) : NULL;
    int x = 24;
    const zxf_kind_t k = e && e->kind == BV_FILE ? zxinfo_kind(e->file) : ZXF_OTHER;
    if (e) x = ui_hint(x, y, UI_BTN_A, e->kind == BV_FILE ? (k == ZXF_AY ? "Play" : "Load and run") : "Open");
    if (zxinfo_is_disk(k) || k == ZXF_MDR) {
        char into[24];
        snprintf(into, sizeof into, "Insert in %c", (k == ZXF_MDR ? '1' : 'A') + v->drive);
        x = ui_hint(x, y, UI_BTN_X, into);
        x = ui_hint(x, y, UI_BTN_SELECT, "Drive");
    } else if (k == ZXF_TAP) {
        x = ui_hint(x, y, UI_BTN_X, "Insert only");
    }
    x = ui_hint(x, y, UI_BTN_B, v->at_root ? "Back" : "Up");
    if (!v->at_root) x = ui_hint(x, y, UI_BTN_FILES, "Close");
    char pos[24];
    const char *t = v->note;
    if (!t) {
        snprintf(pos, sizeof pos, "%d / %d", v->count ? v->sel + 1 : 0, v->count);
        t = pos;
    }
    text_level_max(12);
    text_draw(&font_small, GFX_W - 24 - text_width(&font_small, t, -1), y + 18, t, RAMP_CHROME);
    text_level_max(15);
}
