/*
 * frank-spectrum — the menu screens rendered on the desktop, through the same
 * drawing code as the firmware, to PPM files (host/render.sh makes PNGs of
 * them). The browser's files come from $SD (a copy of the card).
 *
 *   SD=/path/to/card render OUT_DIR
 *
 * PIO=1 shows the colours of the PIO output (the DC-balanced levels); KBD=1
 * the keyboard's hints.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "browser.h"
#include "ff.h"
#include "ingame.h"
#include "settings_ui.h"
#include "ui_core.h"
#include "welcome.h"

/* ---- FatFs on stdio ---- */

static void sd_path(char *out, size_t n, const char *p) {
    const char *root = getenv("SD") ? getenv("SD") : ".";
    snprintf(out, n, "%s/%s", root, p);
}
FRESULT f_open(FIL *f, const char *path, int mode) {
    char p[512];
    sd_path(p, sizeof p, path);
    f->fp = fopen(p, mode & FA_WRITE ? "wb" : "rb");
    return f->fp ? FR_OK : FR_NO_FILE;
}
FRESULT f_read(FIL *f, void *buf, UINT n, UINT *got) {
    *got = (UINT)fread(buf, 1, n, f->fp);
    return FR_OK;
}
FSIZE_t host_size(FILE *f) {
    const long at = ftell(f);
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, at, SEEK_SET);
    return (FSIZE_t)n;
}
FRESULT f_write(FIL *f, const void *buf, UINT n, UINT *put) {
    *put = (UINT)fwrite(buf, 1, n, f->fp);
    return FR_OK;
}
FRESULT f_mkdir(const char *path) {
    char p[512];
    sd_path(p, sizeof p, path);
    return mkdir(p, 0755) ? FR_NO_FILE : FR_OK;
}
FRESULT f_unlink(const char *path) {
    char p[512];
    sd_path(p, sizeof p, path);
    return remove(p) ? FR_NO_FILE : FR_OK;
}
FRESULT f_lseek(FIL *f, FSIZE_t pos) { return fseek(f->fp, (long)pos, SEEK_SET) ? FR_NO_FILE : FR_OK; }
FRESULT f_close(FIL *f) {
    fclose(f->fp);
    return FR_OK;
}
FRESULT f_stat(const char *path, FILINFO *fi) {
    char p[512];
    sd_path(p, sizeof p, path);
    struct stat st;
    if (stat(p, &st)) return FR_NO_FILE;
    if (fi) fi->fsize = (FSIZE_t)st.st_size;
    return FR_OK;
}
FRESULT f_opendir(FFDIR *d, const char *path) {
    sd_path(d->path, sizeof d->path, path);
    d->d = opendir(d->path);
    return d->d ? FR_OK : FR_NO_FILE;
}
FRESULT f_readdir(FFDIR *d, FILINFO *fi) {
    struct dirent *e = readdir(d->d);
    if (!e) {
        fi->fname[0] = 0;
        return FR_OK;
    }
    snprintf(fi->fname, sizeof fi->fname, "%s", e->d_name);
    char p[1024];
    snprintf(p, sizeof p, "%s/%s", d->path, e->d_name);
    struct stat st;
    stat(p, &st);
    fi->fsize = (FSIZE_t)st.st_size;
    fi->fattrib = S_ISDIR(st.st_mode) ? AM_DIR : 0;
    return FR_OK;
}
FRESULT f_closedir(FFDIR *d) {
    closedir(d->d);
    return FR_OK;
}

/* ---- ui_hal on the desktop ---- */

static uint8_t fb[UI_SCREEN_W * UI_SCREEN_H];
static uint32_t pal_shown[256];
static uint32_t ms;
static int pio;
static const char *out_dir;

typedef struct {
    int frame;
    uint32_t buttons;   /* held from this frame on */
    const char *dump;   /* or the screen saved as this */
} step_t;
static const step_t *script;
static int frame;
static uint32_t held_now;

static void write_ppm(const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s%s.ppm", out_dir, name, pio ? "_pio" : "");
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", UI_SCREEN_W, UI_SCREEN_H);
    for (int i = 0; i < UI_SCREEN_W * UI_SCREEN_H; i++) {
        const uint32_t c = ui_hal_quantize(pal_shown[fb[i]]);
        fputc((int)(c >> 16 & 255), f), fputc((int)(c >> 8 & 255), f), fputc((int)(c & 255), f);
    }
    fclose(f);
    printf("%s\n", p);
}

uint8_t *ui_hal_row(int y) { return fb + y * UI_SCREEN_W; }
void ui_hal_wait_vblank(void) {
    ms += 16;
    frame++;
    for (const step_t *st = script; st && st->frame >= 0; st++) {
        if (st->frame != frame) continue;
        if (st->dump) write_ppm(st->dump);
        else held_now = st->buttons;
    }
}
void ui_hal_palette(const uint32_t *rgb) { memcpy(pal_shown, rgb, sizeof pal_shown); }
void *ui_hal_alloc(size_t n) { return calloc(1, n); }
uint32_t ui_hal_ms(void) { return ms; }
uint32_t ui_hal_buttons(void) { return held_now; }
bool ui_hal_kbd_hints(void) { return getenv("KBD") != NULL; }
bool ui_hal_text_crisp(void) { return getenv("CVBS") != NULL; }
int ui_hal_char(void) { return 0; }
int ui_hal_text(void) { return 0; }
int ui_hal_key_pressed(void) { return 0; }
void ui_hal_reset_keys(void) {}
uint32_t ui_hal_quantize(uint32_t c) {
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        int v = (c >> sh) & 255;
        v = pio ? ui_balanced_level(v) : (v >> 4) * 17;
        out |= (uint32_t)v << sh;
    }
    return out;
}

static void run(const step_t *s) {
    script = s;
    frame = 0;
    held_now = 0;
}

/* ---- a settings page to look at (the firmware's are src/frank/menus.c's) ---- */

static int v_model = 1, v_vol = 12, v_stereo = 2, v_on = 1;
static const char *const model_opts[] = {"Spectrum 48K", "Spectrum 128K"};
static const char *const stereo_opts[] = {"Mono", "ABC", "ACB"};
static const si_item_t machine[] = {
    {"Model", SI_RADIO, 0, 1, model_opts, .var = &v_model, .help = "The machine. It starts from its reset when the menu closes."},
};
static const si_item_t sound[] = {
    {"Volume", SI_INT, 0, 16, .var = &v_vol, .help = "Everything the board plays."},
    {"AY stereo", SI_RADIO, 0, 2, stereo_opts, .var = &v_stereo, .help = "Where the three channels are."},
    {"TurboSound", SI_BOOL, .var = &v_on, .help = "A second AY."},
};
/* the firmware's own page of what is plugged in, taken out of menus.c by render.sh: does it fit? */
static struct { int dac, saa, gs, mouse, plus, printer, cart; } cfg = {.dac = 1, .mouse = 1, .printer = 1};
enum { CARTS = 4 };
static bool gs_ok(int v) { return v < 2; }
static bool cart_ok(int v) { return v < 3; }
#include "extras.inc"
static const si_cat_t cats[] = {{"Machine", machine, 1, NULL}, {"Picture", machine, 1, NULL}, {"Sound", sound, 3, NULL}, {"Extras", extras, sizeof extras / sizeof extras[0], NULL},
                                {"Controls", machine, 1, NULL}, {"Media", machine, 1, NULL}, {"System", machine, 1, NULL}};

static const char *in_drive(const char *path) { return strstr(path, ".trd") ? "In drive A" : NULL; }

static const char *menu_text(int i) {
    static const char *const t[] = {"Resume", "Files\tF11", "Save state\tF5", "Load state\tF8", "Tape", "Disks", "Cheats", "Keyboard on the screen", "Reset", "Reset to TR-DOS", "Settings"};
    return t[i];
}
static const char *list_text(int i) {
    static char t[40];
    snprintf(t, sizeof t, "%d  Fast data, %d bytes\ton", i + 1, i * 999);
    return t;
}

int main(int argc, char **argv) {
    out_dir = argc > 1 ? argv[1] : ".";
    pio = getenv("PIO") != NULL;
    static uint8_t rom[16384], shot[SHOT_W * SHOT_H], scr[6912];
    FILE *f = fopen("roms/48.rom", "rb");
    if (!f || fread(rom, 1, sizeof rom, f) != sizeof rom) return 1;
    fclose(f);
    pix_font = rom + 0x3D00;
    ui_init();

    static const step_t s_welcome[] = {{40, 0, "welcome_1"}, {110, 0, "welcome_2"}, {190, 0, "welcome_3"}, {300, 0, "welcome_4"},
                                       {380, 0, "welcome_5"}, {385, UI_BTN_A, NULL}, {-1, 0, NULL}};
    run(s_welcome);
    const welcome_ctx_t wc = {.board = "M2", .version = "1.00", .clocks = "504 / 168 / 126 MHz", .machine = "Spectrum 128K"};
    welcome_run(&wc);

    /* every file of the folder, one after the other */
    static char names[24][16];
    static step_t s_browser[80];
    int n = 0, at = 40, drive = 0;
    const int files = getenv("FILES") ? atoi(getenv("FILES")) : 3;
    s_browser[n++] = (step_t){at, 0, "browser_0"};
    for (int i = 1; i < files && i < 24; i++) {
        snprintf(names[i], sizeof names[i], "browser_%d", i);
        s_browser[n++] = (step_t){at + 2, UI_BTN_DOWN, NULL};
        s_browser[n++] = (step_t){at + 4, 0, NULL};
        s_browser[n++] = (step_t){at + 60, 0, names[i]};
        at += 60;
    }
    s_browser[n++] = (step_t){at + 2, UI_BTN_FILES, NULL};
    s_browser[n++] = (step_t){-1, 0, NULL};
    run(s_browser);
    char dir[128], path[256];
    if (getenv("OPEN")) s_browser[n - 2].buttons = UI_BTN_A;      /* the last one is opened */
    snprintf(dir, sizeof dir, "%s", getenv("DIR") ? getenv("DIR") : "/");
    const browser_ctx_t bc = {.board = "M2", .version = "1.00", .dir = dir, .dir_size = sizeof dir, .where = in_drive, .drive = &drive};
    browser_run(&bc, path, sizeof path);
    if (getenv("OPEN")) printf("opened: %s\n", path);

    static const step_t s_settings[] = {
        {20, UI_BTN_DOWN, NULL}, {22, 0, NULL}, {24, UI_BTN_DOWN, NULL}, {26, 0, NULL},
        {30, UI_BTN_A, NULL}, {32, 0, NULL}, {34, UI_BTN_DOWN, NULL}, {36, 0, NULL}, {60, 0, "settings"},
        {62, UI_BTN_B, NULL}, {64, 0, NULL}, {66, UI_BTN_DOWN, NULL}, {68, 0, NULL}, {70, UI_BTN_A, NULL}, {72, 0, NULL}, {74, UI_BTN_UP, NULL}, {76, 0, NULL}, {100, 0, "extras"},
        {102, UI_BTN_B, NULL}, {104, 0, NULL}, {106, UI_BTN_B, NULL}, {108, 0, NULL}, {-1, 0, NULL}};
    run(s_settings);
    static const settings_ui_ctx_t sc = {.board = "M2", .version = "1.00", .cats = cats, .ncats = 7};
    settings_ui_run(&sc);

    if (getenv("SHOT") && (f = fopen(getenv("SHOT"), "rb"))) {
        if (fread(scr, 1, sizeof scr, f) != sizeof scr) return 1;
        fclose(f);
    }
    memset(shot, 7, sizeof shot);
    for (int y = 0; y < 192; y++)
        for (int x = 0; x < 256; x++) {
            const int a = scr[6144 + y / 8 * 32 + x / 8], on = scr[(y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2 | x / 8] >> (7 - (x & 7)) & 1;
            shot[(y + 24) * SHOT_W + x + 32] = (uint8_t)((a >> 3 & 8) | (on ? a & 7 : a >> 3 & 7));
        }
    static const step_t s_ingame[] = {{28, UI_BTN_DOWN, NULL}, {30, 0, "ingame"}, {32, UI_BTN_B, NULL}, {34, 0, NULL}, {50, 0, "blocks"},
        {52, UI_BTN_B, NULL}, {54, 0, NULL}, {70, UI_BTN_RIGHT, NULL}, {72, 0, "number"}, {74, UI_BTN_B, NULL}, {-1, 0, NULL}};
    run(s_ingame);
    const card_t menu = {.title = "PAUSED", .sub = "Spectrum 128K  \xC2\xB7  Shock Megademo", .n = 11, .text = menu_text, .esc = "resume"};
    const card_t list = {.title = "BLOCKS", .sub = "Dan Dare 2.tzx", .n = 40, .text = list_text};
    card_open(shot);
    card_run(&menu, 0);
    card_run(&list, 17);
    card_number("ADDRESS", "16384 to 65535", 32768, 65535);
    card_close();
    return 0;
}
