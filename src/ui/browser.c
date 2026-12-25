/*
 * frank-spectrum — the file browser (see browser.h)
 *
 * The folder's entries live in PSRAM: an array, their names in a pool.
 * Every frame the loop reads the buttons, moves the choice, and redraws
 * what changed into ui_back, then copies those rectangles in after the
 * vertical blank. The detail column fades: out as soon as the choice moves,
 * in once it has rested (the file is read then).
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "browser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "browser_view.h"
#include "ff.h"
#include "inflate.h"
#include "ui_core.h"
#include "zip.h"
#include "zxinfo.h"
#ifdef PICO_BUILD
#include "frank/psram.h"
#define COLD FRANK_PSRAM_BSS         /* SRAM is short */
#else
#define COLD
#endif

#define MAX_ENTRIES 4096
#define POOL_BYTES (512 * 1024)    /* an archive's folder has 2050 names, and where they are */
#define REST_MS 120   /* the choice still this long: the file is read */

typedef struct {
    uint32_t name;   /* offset in pool */
    uint32_t size;
    uint8_t kind;    /* bv_kind_t */
    uint32_t file, from;   /* on the internet: its name as a file, and where it is; offsets, 0: a folder there */
} ent_t;

static ent_t *ents;
static char *pool;
static int nent;
static uint32_t pool_used;
static char dir[400] COLD;
static int sel, top;
static const browser_ctx_t *ctx;

static const char *name_of(int i) { return pool + ents[i].name; }

static const bv_entry_t *entry_at(int i, void *c) {
    (void)c;
    static bv_entry_t e;
    e.name = name_of(i);
    e.kind = (bv_kind_t)ents[i].kind;
    e.size = ents[i].from ? ents[i].size : e.kind == BV_DIR ? 0 : ents[i].size;
    e.file = ents[i].file ? pool + ents[i].file : e.name;
    return &e;
}

/* ---- the folder ---- */

static int cmp_ent(const void *a, const void *b) {
    const ent_t *x = a, *y = b;
    if (x->kind != y->kind) return x->kind - y->kind;   /* .., folders, files */
    return strcasecmp(pool + x->name, pool + y->name);
}

static void add(const char *name, bv_kind_t kind, uint32_t size) {
    const size_t l = strlen(name) + 1;
    if (nent >= MAX_ENTRIES || pool_used + l > POOL_BYTES) return;
    memcpy(pool + pool_used, name, l);
    ents[nent].name = pool_used;
    ents[nent].kind = (uint8_t)kind;
    ents[nent].size = size;
    ents[nent].file = ents[nent].from = 0;
    pool_used += (uint32_t)l;
    nent++;
}

#define IS_NET 0xFFFFFFFFu     /* the size of the folder that is no folder of the card */
static bool is_net(const char *path) { return !strncmp(path, "net:", 4); }
static bool load_net(const char *path);

static uint8_t *zip;   /* the archive that `dir` is, or NULL */
static bool is_zip(const char *name);
static bool load_zip(const char *path);

static bool load_dir(const char *path) {
    if (!ents) ents = ui_hal_alloc(MAX_ENTRIES * sizeof *ents);
    if (!pool) pool = ui_hal_alloc(POOL_BYTES);
    FFDIR d;
    if (ents && pool && is_net(path)) return load_net(path);
    if (ents && pool && is_zip(path)) return load_zip(path);
    if (!ents || !pool || f_opendir(&d, path) != FR_OK) return false;
    free(zip);
    zip = NULL;
    nent = 0;
    pool_used = 0;
    snprintf(dir, sizeof dir, "%s", path);
    if (ctx->net && !strcmp(dir, "/")) add("Internet", BV_DIR, IS_NET);
    const bool roms = strcasecmp(dir, "/spectrum") != 0;   /* those there are the machines' */
    if (strcmp(dir, "/")) add("..", BV_UP, 0);
    FILINFO fi;
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
        if (fi.fname[0] == '.' || fi.fattrib & (AM_HID | AM_SYS)) continue;   /* hidden; macOS's ._ files too */
        if (fi.fattrib & AM_DIR) {
            if (!strcasecmp(fi.fname, "System Volume Information")) continue;
            add(fi.fname, BV_DIR, 0);
        } else if (is_zip(fi.fname)) {
            add(fi.fname, BV_DIR, 0);
        } else if (zxinfo_kind(fi.fname) != ZXF_OTHER && (roms || zxinfo_kind(fi.fname) != ZXF_ROM)) {
            add(fi.fname, BV_FILE, (uint32_t)fi.fsize);
        }
    }
    f_closedir(&d);
    qsort(ents, (size_t)nent, sizeof *ents, cmp_ent);
    sel = top = 0;
    return true;
}

/* ---- ZIP files are folders too ---- */

#define ZIP_MOST (3u << 20)   /* of a file, and of what is in it */

static size_t zip_size;

static bool is_zip(const char *name) {
    const size_t l = strlen(name);
    return l > 4 && !strcasecmp(name + l - 4, ".zip");
}

static uint8_t *read_zip(const char *path, size_t *bytes) {
    FIL f;
    UINT got = 0;
    if (f_open(&f, path, FA_READ) != FR_OK) return NULL;
    const size_t size = (size_t)f_size(&f);
    uint8_t *const d = size && size <= ZIP_MOST ? ui_hal_alloc(size) : NULL;
    const bool ok = d && f_read(&f, d, (UINT)size, &got) == FR_OK && got == size;
    f_close(&f);
    if (!ok) { free(d); return NULL; }
    *bytes = size;
    return d;
}

static bool of_use(const zip_entry_t *e) { return zxinfo_kind(e->name) != ZXF_OTHER && !strstr(e->name, "__MACOSX"); }

static bool load_zip(const char *path) {
    size_t size;
    uint8_t *const d = read_zip(path, &size);
    if (!d) return false;
    free(zip);
    zip = d;
    zip_size = size;
    snprintf(dir, sizeof dir, "%s", path);
    nent = 0;
    pool_used = 0;
    add("..", BV_UP, 0);
    zip_entry_t e;
    for (uint32_t pos = 0; zip_next(zip, zip_size, &pos, &e);)
        if (of_use(&e)) add(e.name, BV_FILE, e.size);
    qsort(ents, (size_t)nent, sizeof *ents, cmp_ent);
    sel = top = 0;
    return true;
}

/* what is in it under that name, in memory of its own; NULL: it cannot be had */
static uint8_t *from_zip(const char *name, uint32_t *size) {
    zip_entry_t e;
    for (uint32_t pos = 0; zip_next(zip, zip_size, &pos, &e);) {
        if (strcmp(e.name, name) || e.size > ZIP_MOST) continue;
        uint8_t *const d = ui_hal_alloc(e.size + 1);
        if (d && zip_unpack(zip, zip_size, &e, d)) { *size = e.size; return d; }
        free(d);
        return NULL;
    }
    return NULL;
}

/* A file of its own on the card, so that a disk can be written to and a tape's states have a name:
 * /spectrum/unzipped/ZIP'S NAME-CRC/NAME. The CRC, because another folder may have another ZIP of that name. */
static bool own_path(const char *name, char *path, size_t n, bool make) {
    char stem[96];
    const char *s = strrchr(dir, '/'), *const base = strrchr(name, '/');
    zip_entry_t e;
    uint32_t pos = 0;
    do if (!zip_next(zip, zip_size, &pos, &e)) return false;
    while (strcmp(e.name, name));
    snprintf(stem, sizeof stem, "%s", s ? s + 1 : dir);
    if (is_zip(stem)) stem[strlen(stem) - 4] = 0;
    snprintf(path, n, "/spectrum/unzipped/%s-%08lx", stem, (unsigned long)e.crc);
    if (make) {
        f_mkdir("/spectrum");
        f_mkdir("/spectrum/unzipped");
        f_mkdir(path);
    }
    snprintf(path + strlen(path), n - strlen(path), "/%s", base ? base + 1 : name);
    return true;
}

/* one that is there already is what has been written to */
static bool take_out(const char *name, char *path, size_t n) {
    FILINFO fi;
    FIL f;
    if (!own_path(name, path, n, true)) return false;
    if (f_stat(path, &fi) == FR_OK && fi.fsize) return true;
    uint32_t size = 0;
    UINT put = 0;
    uint8_t *const d = from_zip(name, &size);
    if (!d) return false;
    bool ok = f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK;
    if (ok) {
        ok = f_write(&f, d, size, &put) == FR_OK && put == size;
        ok = f_close(&f) == FR_OK && ok;
        if (!ok) f_unlink(path);
    }
    free(d);
    return ok;
}

/* ---- the internet ---- */

static char footer_text[64];
static const char *footer_note;
static uint32_t note_until;      /* it goes then; 0: it stays */
static char net_back[400] COLD;       /* a ZIP came from there: up is there again */
static char net_zip[300] COLD, net_name[160] COLD;

static void show_note(const char *s, uint32_t ms) {
    snprintf(footer_text, sizeof footer_text, "%s", s);
    footer_note = footer_text;
    note_until = ms ? ui_hal_ms() + ms : 0;
}

static void draw_footer(void);
static uint32_t waits_since, waits_said, bytes_there, bytes_all;

bool browser_wait(void) {
    const uint32_t now = ui_hal_ms();
    if (!waits_said || now - waits_said > 250) {
        char s[64];
        if (bytes_all) snprintf(s, sizeof s, "%u of %u KB", (unsigned)(bytes_there / 1024), (unsigned)((bytes_all + 1023) / 1024));
        else if (bytes_there) snprintf(s, sizeof s, "%u KB", (unsigned)(bytes_there / 1024));
        else snprintf(s, sizeof s, "Asking%.*s", (int)((now - waits_since) / 500 % 4), "...");
        show_note(s, 0);
        waits_said = now;
        draw_footer();
        ui_hal_wait_vblank();
        ui_copy_rect(BV_FOOTER_RECT);
    } else ui_hal_wait_vblank();
    return !(ui_input(NULL) & UI_BTN_B);
}

void browser_progress(uint32_t done, uint32_t all) { bytes_there = done, bytes_all = all; }

static void net_begin(void) {
    waits_since = ui_hal_ms();
    waits_said = bytes_there = bytes_all = 0;
    ctx->net->fast(true);
}

static void net_entry(void *c, const char *name, const char *file, uint32_t size, const char *from) {
    (void)c;
    const bool packed = file && is_zip(file);
    if (file && !packed && (zxinfo_kind(file) == ZXF_OTHER || zxinfo_kind(file) == ZXF_ROM)) return;
    const int was = nent;
    add(name, file && !packed ? BV_FILE : BV_DIR, size);
    if (nent == was || !file) return;
    const size_t a = strlen(file) + 1, b = strlen(from) + 1;
    if (pool_used + a + b > POOL_BYTES) { nent--; return; }
    ents[was].file = pool_used;
    memcpy(pool + pool_used, file, a);
    ents[was].from = pool_used + (uint32_t)a;
    memcpy(pool + pool_used + a, from, b);
    pool_used += (uint32_t)(a + b);
}

/* what is there now stays until the new list is whole */
static bool load_net(const char *path) {
    static ent_t *other;
    static char *other_pool;
    ent_t *const was = ents;
    char *const was_pool = pool;
    const int was_n = nent;
    const uint32_t was_used = pool_used;
    if (!ctx->net) return false;
    if (!other) other = ui_hal_alloc(MAX_ENTRIES * sizeof *other);
    if (!other_pool) other_pool = ui_hal_alloc(POOL_BYTES);
    if (!other || !other_pool) { show_note("No memory for it", 4000); return false; }
    /* the footer is drawn from the old list meanwhile: it only asks for its chosen entry */
    ents = other, pool = other_pool;
    nent = 0, pool_used = 1;            /* 0 is no offset */
    add("..", BV_UP, 0);
    const int old_sel = sel;
    sel = 0;
    net_begin();
    const bool ok = ctx->net->list(path, net_entry, NULL);
    if (!ok && nent < 2) {
        ents = was, pool = was_pool, nent = was_n, pool_used = was_used, sel = old_sel;
        show_note(ctx->net->why(), 6000);
        return false;
    }
    other = was, other_pool = was_pool;
    if (ok) footer_note = NULL;
    else show_note(ctx->net->why(), 6000);
    free(zip);
    zip = NULL;
    snprintf(dir, sizeof dir, "%s", path);
    qsort(ents, (size_t)nent, sizeof *ents, cmp_ent);
    sel = top = 0;
    return true;
}

/* An entry's file, in the card: /spectrum/online/CRC/NAME. What is there with that CRC and name came before, and may have been
 * written to since: it stays. */
static bool fetch(int i, char *path, size_t n) {
    uint32_t size = 0;
    UINT put = 0;
    FILINFO fi;
    FIL f;
    net_begin();
    uint8_t *const d = ctx->net->get(dir, pool + ents[i].from, &size);
    if (!d) { show_note(ctx->net->why(), 6000); return false; }
    snprintf(path, n, "/spectrum/online/%08lx", (unsigned long)crc32_of(0, d, size));
    f_mkdir("/spectrum");
    f_mkdir("/spectrum/online");
    f_mkdir(path);
    snprintf(path + strlen(path), n - strlen(path), "/%.120s", pool + ents[i].file);
    bool ok = f_stat(path, &fi) == FR_OK && fi.fsize == size;
    if (!ok && f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
        ok = f_write(&f, d, size, &put) == FR_OK && put == size;
        ok = f_close(&f) == FR_OK && ok;
        if (!ok) f_unlink(path);
    }
    free(d);
    if (ok) footer_note = NULL;
    else show_note("It cannot be written to the card", 6000);
    return ok;
}

/* A ZIP with one file in it is that file: taken out of it, its path in the ZIP's place. The list stays the internet's. */
static bool only_one(char *path, size_t n) {
    zip_entry_t e, one = {0};
    int many = 0;
    char back[sizeof dir];
    if (!(zip = read_zip(path, &zip_size))) return false;
    for (uint32_t pos = 0; zip_next(zip, zip_size, &pos, &e);) if (of_use(&e)) one = e, many++;
    memcpy(back, dir, sizeof dir);
    snprintf(dir, sizeof dir, "%s", path);
    const bool ok = many == 1 && take_out(one.name, path, n);
    memcpy(dir, back, sizeof dir);
    free(zip);
    zip = NULL;
    return ok;
}

static void child_path(char *out, size_t n, const char *name) {
    snprintf(out, n, "%s%s%s", dir, strcmp(dir, "/") ? "/" : "", name);
}

static int find_name(const char *name) {
    for (int i = 0; i < nent; i++)
        if (!strcasecmp(name_of(i), name)) return i;
    return -1;
}

static void keep_in_view(void) {
    if (sel < top) top = sel;
    if (sel >= top + BV_ROWS) top = sel - BV_ROWS + 1;
    if (top > nent - BV_ROWS) top = nent - BV_ROWS;
    if (top < 0) top = 0;
}

/* "SD / ZX / GAMES" */
static void crumbs(char *out, size_t n) {
    snprintf(out, n, is_net(dir) ? "INTERNET" : "SD");
    const char *p = is_net(dir) ? dir + 4 : dir;
    while (*p) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *e = strchr(p, '/');
        const int l = e ? (int)(e - p) : (int)strlen(p);
        snprintf(out + strlen(out), n - strlen(out), " / %.*s", l, p);
        p += l;
    }
}

/* ---- the chosen file ---- */

#define HEAD (192 * 1024)   /* this much of a file is read to tell what it is */

static zxinfo_t *info;   /* PSRAM */
static uint8_t *head;
static bool have_info;
static const char *where;

static void load_detail(int i) {
    have_info = false;
    if (i < 0 || i >= nent || ents[i].kind != BV_FILE || ents[i].from) return;
    if (!info) info = ui_hal_alloc(sizeof *info);
    if (!head) head = ui_hal_alloc(HEAD);
    if (!info || !head) return;
    char path[300];
    FILINFO fi;
    const bool own = zip && own_path(name_of(i), path, sizeof path, false) && f_stat(path, &fi) == FR_OK && fi.fsize;
    if (zip && !own) {
        uint32_t size = 0;
        uint8_t *const d = from_zip(name_of(i), &size);
        if (!d) return;
        zxinfo_parse(info, name_of(i), d, size, size, pix_font);
        free(d);
        where = NULL;
        have_info = true;
        return;
    }
    if (!own) child_path(path, sizeof path, name_of(i));
    FIL f;
    UINT got = 0;
    if (f_open(&f, path, FA_READ) != FR_OK) return;
    if (f_read(&f, head, HEAD, &got) != FR_OK) got = 0;
    f_close(&f);
    zxinfo_parse(info, name_of(i), head, got, own ? (uint32_t)fi.fsize : ents[i].size, pix_font);
    where = ctx->where ? ctx->where(path) : NULL;
    have_info = true;
}

/* the preview's 16 colours, at level 0..15 of their brightness */
static void detail_palette(int level) {
    for (int i = 0; i < 16; i++) pal_set(ART_BASE + i, pal_mix(0, theme_zx(i), level * 256 / 15));
}

/* ---- drawing ---- */

static char crumb_text[300] COLD;
static bv_t view(int detail_for) {
    bv_t v = {
        .path = crumb_text,
        .entry = entry_at,
        .count = nent,
        .sel = sel,
        .top = top,
        .drive = *ctx->drive,
        .note = footer_note,
        .at_root = !strcmp(dir, "/"),
    };
    if (detail_for >= 0 && have_info) v.info = info, v.where = where;
    return v;
}

static void draw_list(void) {
    ui_back_restore(BV_LIST_RECT);
    const bv_t v = view(-1);
    gfx_target(ui_back);
    bv_draw_list(&v);
}

static void draw_footer(void) {
    ui_back_restore(BV_FOOTER_RECT);
    const bv_t v = view(-1);
    gfx_target(ui_back);
    bv_draw_footer(&v);
}

/* the detail at level 0..15 (0: an empty screen) */
static void draw_detail(int detail_for, int level) {
    ui_back_restore(BV_DETAIL_RECT);
    bv_t v = view(detail_for);
    if (detail_for >= 0 && detail_for < nent && level > 0) v.sel = detail_for;
    else v.info = NULL;
    gfx_target(ui_back);
    text_level_max(level < 1 ? 1 : level);
    bv_draw_detail(&v, level);
    text_level_max(15);
}

/* ---- the loop ---- */

browser_result_t browser_run(const browser_ctx_t *c, char *path, size_t n) {
    ctx = c;
    footer_note = NULL;
    /* the folder left last time, the Spectrum's folder, the card's root; the internet is as it was */
    if (c->net && nent && is_net(dir)) {}
    else if (!load_dir(c->dir) && !load_dir("/ZX")) load_dir("/");
    if (!is_net(dir) && c->last && c->last[0]) {
        const char *s = strrchr(c->last, '/');
        const int i = find_name(s ? s + 1 : c->last);
        if (i >= 0) sel = i;
    }
    keep_in_view();
    crumbs(crumb_text, sizeof crumb_text);

    theme_load_palette();
    detail_palette(15);
    gfx_target(ui_bg);
    bv_draw_page(c->board, c->version);
    memcpy(ui_back, ui_bg, GFX_W * GFX_H);
    load_detail(sel);
    int detail_for = sel, level = 15, target = 15;
    draw_list();
    draw_footer();
    draw_detail(detail_for, level);
    ui_show(0);
    ui_present();
    ui_fade_in(12);
    ui_input_flush();

    uint32_t moved_at = ui_hal_ms();
    char typed[16] = "";
    uint32_t typed_at = 0;
    browser_result_t result;
    for (;;) {
        uint32_t held;
        const uint32_t in = ui_input(&held), now = ui_hal_ms();
        bool list_dirty = false, footer_dirty = ui_hints_stale(), detail_dirty = false;
        int old = sel;

        if (in & UI_BTN_UP) sel--;
        if (in & UI_BTN_DOWN) sel++;
        if (in & (UI_BTN_L | UI_BTN_LEFT)) sel -= BV_ROWS;
        if (in & (UI_BTN_R | UI_BTN_RIGHT)) sel += BV_ROWS;
        if (in & (UI_BTN_UP | UI_BTN_DOWN)) {   /* the ends wrap round */
            if (sel < 0) sel = nent - 1;
            if (sel >= nent) sel = 0;
        }
        if (sel < 0) sel = 0;
        if (sel >= nent) sel = nent ? nent - 1 : 0;

        /* typing: the first entry that starts with what was typed */
        const int ch = ui_hal_char();
        if (ch) {
            if (now - typed_at > 1000) typed[0] = 0;
            typed_at = now;
            const size_t l = strlen(typed);
            if (l + 1 < sizeof typed) typed[l] = (char)ch, typed[l + 1] = 0;
            for (int i = 0; i < nent; i++)
                if (ents[i].kind != BV_UP && !strncasecmp(name_of(i), typed, strlen(typed))) {
                    sel = i;
                    break;
                }
        }

        if (footer_note && note_until && (int32_t)(now - note_until) >= 0) footer_note = NULL, footer_dirty = true;
        const bool open = (in & UI_BTN_A) && nent;
        const bool file = nent && ents[sel].kind == BV_FILE;
        const zxf_kind_t k = file ? zxinfo_kind(entry_at(sel, NULL)->file) : ZXF_OTHER;
        if (k == ZXF_DSK) *c->drive &= 1;   /* a +3 has two */
        if ((in & UI_BTN_SELECT) && (zxinfo_is_disk(k) || k == ZXF_MDR)) {
            *c->drive = (*c->drive + 1) % (k == ZXF_DSK ? 2 : 4);
            footer_dirty = true;
        }
        if ((open && file) || ((in & UI_BTN_X) && (k == ZXF_TAP || k == ZXF_MDR || zxinfo_is_disk(k)))) {
            if (ents[sel].from) {
                const bool ok = fetch(sel, path, n);
                draw_footer();
                ui_hal_wait_vblank();
                ui_copy_rect(BV_FOOTER_RECT);
                if (!ok) continue;
            } else if (!zip) child_path(path, n, name_of(sel));
            else if (!take_out(name_of(sel), path, n)) snprintf(path, n, "%s/%s", dir, name_of(sel));   /* it says that it cannot be used */
            result = open ? BROWSER_LOAD : BROWSER_MOUNT;
            break;
        }
        if (in & UI_BTN_MENU) {
            result = BROWSER_MENU;
            break;
        }
        if (in & (UI_BTN_FILES | UI_BTN_START)) {
            result = BROWSER_BACK;
            break;
        }
        const bool at_root = !strcmp(dir, "/");
        char came[300] = "";           /* a ZIP that was fetched just now */
        const bool up = ((in & UI_BTN_B) && !at_root) || (open && ents[sel].kind == BV_UP);
        if ((in & UI_BTN_B) && at_root) {
            result = BROWSER_BACK;
            break;
        }
        if ((open && ents[sel].kind == BV_DIR) || up) {
            char next[400], from[160] = "";
            if (up && !strcmp(dir, "net:")) {
                snprintf(next, sizeof next, "/");
                snprintf(from, sizeof from, "Internet");
            } else if (up && net_back[0] && !strcmp(dir, net_zip)) {
                snprintf(next, sizeof next, "%s", net_back);
                snprintf(from, sizeof from, "%s", net_name);
            } else if (up) {
                /* up: the folder we leave is chosen there */
                snprintf(next, sizeof next, "%s", dir);
                char *slash = strrchr(next, '/');
                snprintf(from, sizeof from, "%s", slash ? slash + 1 : "");
                if (slash == next) next[1] = 0;
                else if (slash) *slash = 0;
            } else {
                if (ents[sel].size == IS_NET && at_root) snprintf(next, sizeof next, "net:");
                else if (ents[sel].from) {
                    if (fetch(sel, came, sizeof came)) {
                        snprintf(path, n, "%s", came);
                        if (only_one(path, n)) {        /* that is what was meant */
                            result = BROWSER_LOAD;
                            break;
                        }
                        snprintf(net_back, sizeof net_back, "%s", dir);
                        snprintf(net_name, sizeof net_name, "%s", name_of(sel));
                        snprintf(net_zip, sizeof net_zip, "%s", came);
                    }
                    snprintf(next, sizeof next, "%s", came);
                } else child_path(next, sizeof next, name_of(sel));
            }
            for (; level > 0; level = level > 5 ? level - 5 : 0) {
                draw_detail(detail_for, level);
                detail_palette(level);
                ui_show(256);
                ui_hal_wait_vblank();
                ui_copy_rect(BV_DETAIL_RECT);
            }
            if (next[0] && load_dir(next)) {
                const int i = from[0] ? find_name(from) : -1;
                if (i >= 0) sel = i;
                keep_in_view();
                crumbs(crumb_text, sizeof crumb_text);
            }
            detail_for = -1;
            target = 0;
            moved_at = now;
            list_dirty = footer_dirty = detail_dirty = true;
            old = -1;
        }

        if (sel != old) {
            keep_in_view();
            list_dirty = footer_dirty = true;
            moved_at = now;
            target = 0;   /* the old details out */
        }

        /* the details of a choice that has rested, read once the old ones are out */
        if (detail_for != sel && level == 0 && now - moved_at >= REST_MS && !(held & (UI_BTN_UP | UI_BTN_DOWN))) {
            load_detail(sel);
            detail_for = sel;
            target = 15;
        }
        if (detail_for == sel && level == 0 && target == 0) target = 15;   /* moved back to it */
        if (level != target) {
            level = target > level ? (level + 3 > 15 ? 15 : level + 3) : (level > 5 ? level - 5 : 0);
            detail_palette(level);
            ui_show(256);
            detail_dirty = true;
        }

        if (list_dirty) draw_list();
        if (footer_dirty) draw_footer();
        if (detail_dirty) draw_detail(detail_for, level);
        ui_hal_wait_vblank();
        if (list_dirty) ui_copy_rect(BV_LIST_RECT);
        if (footer_dirty) ui_copy_rect(BV_FOOTER_RECT);
        if (detail_dirty) ui_copy_rect(BV_DETAIL_RECT);
    }
    if (!is_net(dir)) snprintf(c->dir, c->dir_size, "%s", dir);
    if (c->net) c->net->fast(false);
    ui_fade_out(result == BROWSER_MENU ? 8 : 12);
    return result;
}
