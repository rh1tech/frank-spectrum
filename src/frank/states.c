/*
 * frank-spectrum: what one keeps of a session: states, tapes that were saved to, new disks,
 * pictures, cheats, and the last minute to go back into
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "aytune.h"
#include "debug.h"
#include "frank/platform.h"
#include "history.h"
#include "inflate.h"
#include "ingame.h"
#include "printer.h"
#include "pico/stdlib.h"
#include "rzx.h"
#include "rzxrec.h"
#include "snapshot.h"
#include "szx.h"
#include "tape.h"
#include "ui_core.h"
#include "zxinfo.h"

extern const uint8_t rom_48[];

/* the last part of a path, without its end */
static void stem_of(char *to, size_t room, const char *path)
{
    const char *const slash = strrchr(path, '/');
    char *dot;
    snprintf(to, room, "%s", slash ? slash + 1 : path);
    if ((dot = strrchr(to, '.')) && dot != to) *dot = 0;
}

/* ---- states: eight for each program, and the quick one ---- */

static void state_path(char *to, size_t room, int slot)
{
    char name[96];
    if (last_file[0]) stem_of(name, sizeof name, last_file);
    else snprintf(name, sizeof name, "%s", zx_models[machine_model].id);
    snprintf(to, room, "/spectrum/states/%.80s.%d.szx", name, slot);
}

bool state_there(int slot)
{
    char path[160];
    FILINFO f;
    state_path(path, sizeof path, slot);
    return f_stat(path, &f) == FR_OK;
}

static bool write_state(int model) { return szx_save(model, file_put); }

bool state_save(int slot)
{
    char path[160];
    bool ok;
    if (aytune_active()) return false;
    if (shadow_in_now()) { overlay_say("Not while its menu is there"); return false; }
    state_path(path, sizeof path, slot);
    f_mkdir("/spectrum");
    f_mkdir("/spectrum/states");
    ok = file_whole(path, write_state, machine_model);
    printf("state: %s %s\n", path, ok ? "saved" : "COULD NOT BE SAVED");
    if (slot) overlay_say(ok ? "State %d saved" : "Not saved: is the card full?", slot);
    else overlay_say(ok ? "Quick state saved" : "Not saved: is the card full?");
    return ok;
}

bool state_load(int slot)
{
    char path[160];
    UINT size = 0;
    uint8_t *p;
    int model;
    bool ok;
    state_path(path, sizeof path, slot);
    if (!(p = file_load(path, &size))) { overlay_say("No such state yet"); return false; }
    model = snapshot_model(path, p, size);
    ok = model >= 0 && start_model(model) && snapshot_load(path, p, size);
    free(p);
    printf("state: %s %s\n", path, ok ? "is back" : "refused");
    overlay_say(ok ? "State loaded" : "That state is broken");
    return ok;
}

/* its picture, as the cards have them behind them */
const uint8_t *state_shot(int slot)
{
    enum { HEAD = 40960 };
    static uint8_t *head, *shot;
    static zxinfo_t *info;
    char path[160];
    FIL f;
    UINT n = 0;
    state_path(path, sizeof path, slot);
    if (!head) head = frank_psram_malloc(HEAD);
    if (!info) info = frank_psram_malloc(sizeof *info);
    if (!shot) shot = frank_psram_malloc(SHOT_W * SHOT_H);
    if (!head || !info || !shot || f_open(&f, path, FA_READ) != FR_OK) return NULL;
    f_read(&f, head, HEAD, &n);
    zxinfo_parse(info, path, head, n, (size_t)f_size(&f), rom_48 + 0x3D00);
    f_close(&f);
    memset(shot, info->border, SHOT_W * SHOT_H);
    for (int y = 0; y < 192; y++) for (int x = 0; x < 256; x++) {
        const int a = info->screen[6144 + y / 8 * 32 + x / 8];
        const int on = info->screen[(y & 0xC0) << 5 | (y & 7) << 8 | (y & 0x38) << 2 | x / 8] >> (7 - (x & 7)) & 1;
        shot[(y + 24) * SHOT_W + x + 32] = (uint8_t)((a >> 3 & 8) | (on ? a & 7 : a >> 3 & 7));
    }
    return shot;
}

/* ---- the last minute ---- */

void back_step(void)
{
    const bool plays = tape_playing(), records = rec_active();
    if (rzx_active()) overlay_say("The recording ends here: play on");
    if (!history_undo()) { overlay_say(cfg.go_back ? "Nothing to go back to" : "Going back is off"); return; }
    rzx_close();                            /* its place is another now: go on by hand */
    tape_play(plays);                       /* its time is another now */
    if (records) overlay_say(rec_active() ? "Back; so is the recording" : "Back to before the recording");
    else overlay_say("Back 2 seconds (%d left)", history_marks());
}

/* ---- a recording: RZX, onto the card as it is played ---- */

static FIL rec_f FRANK_PSRAM_BSS;
static char rec_path[160] FRANK_PSRAM_BSS;
static bool rec_open;
static uint32_t rec_us;                     /* the longest that the card took */
static bool rec_put(const void *p, size_t n)
{
    UINT done = 0;
    const uint32_t t = time_us_32();
    const bool ok = f_write(&rec_f, p, (UINT)n, &done) == FR_OK && done == n;
    if (time_us_32() - t > rec_us) rec_us = time_us_32() - t;
    return ok;
}
static bool rec_seek(uint32_t at) { return f_lseek(&rec_f, at) == FR_OK; }
static bool rec_cut(void) { return f_truncate(&rec_f) == FR_OK; }
static bool rec_sync(void) { return f_sync(&rec_f) == FR_OK; }

void rec_begin(void)
{
    static const rec_file_t to = { rec_put, rec_seek, rec_cut, rec_sync };
    char name[96];
    if (rzx_active() || aytune_active()) { overlay_say("Not while that plays"); return; }
    if (rec_active()) return;
    if (!rec_can() || debug_part()) { overlay_say("Not with this machine and its extras"); return; }
    if (last_file[0]) stem_of(name, sizeof name, last_file);
    else snprintf(name, sizeof name, "%s", zx_models[machine_model].id);
    f_mkdir("/spectrum");
    f_mkdir("/spectrum/recordings");
    snprintf(rec_path, sizeof rec_path, "/spectrum/recordings/%.80s.rzx", name);
    file_new_name(rec_path, sizeof rec_path, ".rzx");
    tape_play(false);
    if (f_open(&rec_f, rec_path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) { overlay_say("Not saved: is the card full?"); return; }
    rec_open = true;
    rec_us = 0;
    if (rec_start(machine_model, &to)) overlay_say("Recording. The menu stops it");
    else { f_close(&rec_f); rec_open = false; f_unlink(rec_path); overlay_say("It cannot be recorded"); }
    printf("rec: %s %s\n", rec_path, rec_open ? "begun" : "REFUSED");
}

/* it has ended, whoever ended it */
void rec_tick(void)
{
    bool ok;
    if (!rec_open || rec_active()) return;
    ok = rec_stop();
    ok = f_close(&rec_f) == FR_OK && ok;
    rec_open = false;
    overlay_say(ok ? "The recording is saved" : "Not saved: is the card full?");
    printf("rec: %s, %u frames, %s, the card took %lu us at most\n", rec_path, rec_frames(), ok ? "saved" : "BROKEN", (unsigned long)rec_us);
}

static void cmd_rec(const char *a)
{
    if (away()) return;
    if (!strcmp(a, "start")) rec_begin();
    else if (!strcmp(a, "stop")) rec_stop();
    else printf("rec: %s, %u frames\n", rec_active() ? "on" : "off", rec_frames());
}

/* ---- what a program SAVEs to tape ---- */

static char recorded[64] FRANK_PSRAM_BSS;   /* the file it goes to */
static bool record(const uint8_t *data, size_t n)
{
    static FIL f FRANK_PSRAM_BSS;
    static unsigned left;
    UINT done = 0;
    if (!left) {
        if (!recorded[0]) snprintf(recorded, sizeof recorded, "/spectrum/saved.tap");
        f_mkdir("/spectrum");
        if (f_open(&f, recorded, FA_WRITE | FA_OPEN_APPEND) != FR_OK) { overlay_say("The tape cannot be saved"); return false; }
        left = 2 + data[0] + data[1] * 256u;
    }
    f_write(&f, data, (UINT)n, &done);
    left = done == n && n <= left ? left - (unsigned)n : 0;
    if (left) return true;
    f_close(&f);
    if (done == n) overlay_say("Saved to %s", strrchr(recorded, '/') + 1);
    else overlay_say("Not saved: is the card full?");
    return done == n;
}

/* fast, it is the ROM that is put further on: no recording can have that */
void record_tick(void) { if (!rzx_active() && tape_save_frame(cfg.fast_tape && !rec_active(), record) && !rec_active()) history_hole(); }
const char *record_name(void) { return recorded[0] ? strrchr(recorded, '/') + 1 : "saved.tap"; }

void record_new(void)
{
    f_mkdir("/spectrum");
    snprintf(recorded, sizeof recorded, "/spectrum/tape.tap");
    file_new_name(recorded, sizeof recorded, ".tap");
    overlay_say("SAVE goes to %s", record_name());
}

/* the recorded tape into the recorder, from its start */
void record_insert(void)
{
    char path[64];
    snprintf(path, sizeof path, "%s", recorded[0] ? recorded : "/spectrum/saved.tap");
    overlay_say(open_file(path, false) ? "%s is in" : "Nothing was saved yet", record_name());
}

/* ---- new disks ---- */

static bool write_blank(int i)
{
    static uint8_t t[4096] FRANK_PSRAM_BSS;
    (void)i;
    memset(t, 0, sizeof t);
    t[0x8E1] = 0; t[0x8E2] = 1; t[0x8E3] = 0x16;        /* the first free sector, 80 tracks of two sides */
    t[0x8E5] = 0xF0; t[0x8E6] = 0x09; t[0x8E7] = 0x10;  /* 2544 are free; TR-DOS */
    memset(t + 0x8EA, ' ', 9);
    memcpy(t + 0x8F5, "blank   ", 8);
    for (int k = 0; k < 160; k++) {
        if (!file_put(t, sizeof t)) return false;
        memset(t, 0, sizeof t);
    }
    return true;
}

void disk_new(bool three, int drive)
{
    char path[64] = "/spectrum/disk.trd";
    bool ok;
    f_mkdir("/spectrum");
    file_new_name(path, sizeof path, three ? ".dsk" : ".trd");
    ok = three ? disk_blank_file(path, drive) : file_whole(path, write_blank, 0) && insert_disk(drive, path);
    overlay_say(ok ? "%s is in drive %c" : "No new disk: is the card full?", strrchr(path, '/') + 1, 'A' + drive);
}

/* ---- pictures ---- */

static uint32_t adler_a, adler_b, crc;
static bool png_ok;
static void png_put(const void *p, size_t n) { crc = crc32_of(crc, p, n); png_ok = png_ok && file_put(p, n); }
static void png_32(uint32_t v) { const uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; png_put(b, 4); }
static void png_begin(const char *id, uint32_t n) { png_32(n); crc = 0; png_put(id, 4); }
static void png_end(void) { const uint32_t c = crc; png_32(c); }

static uint8_t png_row[ZX_W * 2 + 1] FRANK_PSRAM_BSS;

static void png_start(int w, int h, int depth, const uint32_t *colours, int n)
{
    const uint8_t head[13] = { 0, 0, (uint8_t)(w >> 8), (uint8_t)w, 0, 0, (uint8_t)(h >> 8), (uint8_t)h, (uint8_t)depth, 3 };
    png_ok = true;
    file_put("\x89PNG\r\n\x1A\n", 8);
    png_begin("IHDR", 13); png_put(head, 13); png_end();
    png_begin("PLTE", (uint32_t)n * 3);
    for (int k = 0; k < n; k++) { const uint8_t rgb[3] = { (uint8_t)(colours[k] >> 16), (uint8_t)(colours[k] >> 8), (uint8_t)colours[k] }; png_put(rgb, 3); }
    png_end();
    png_begin("IDAT", 2 + (uint32_t)h * (5 + (uint32_t)(w * depth / 8 + 1)) + 4);
    png_put("\x78\x01", 2);
    adler_a = 1; adler_b = 0;
}

/* png_row: a 0, and then the pixels; nothing is packed */
static void png_line(int bytes, bool last)
{
    const uint8_t block[5] = { last, (uint8_t)bytes, (uint8_t)(bytes >> 8), (uint8_t)~bytes, (uint8_t)(~bytes >> 8) };
    png_row[0] = 0;
    for (int k = 0; k < bytes; k++) { adler_a = (adler_a + png_row[k]) % 65521; adler_b = (adler_b + adler_a) % 65521; }
    png_put(block, 5);
    png_put(png_row, (size_t)bytes);
}

static void png_finish(void)
{
    png_32(adler_b << 16 | adler_a);
    png_end();
    png_begin("IEND", 0);
    png_end();
}

/* four bits a pixel, eight with ULAplus's colours; a Timex's in 512 across is twice as wide, and as high */
static bool write_png(int i)
{
    static uint32_t colours[80] FRANK_PSRAM_BSS;
    const uint8_t *const fb = shown;
    const bool plus = zx.plus_on;
    bool wide = false;
    int w, h;
    (void)i;
    if (plus) wide = zx.model->paging == PAGING_TIMEX && zx.mode & 4;
    else if (!shown_mixed()) for (int k = 0; k < ZX_H * 8; k++) wide |= fb[ZX_PICTURE + k] != 0;
    w = ZX_W << wide; h = ZX_H << wide;
    for (int k = 0; k < 16; k++) colours[k] = video_colour(k);
    for (int k = 0; k < 64; k++) { const uint32_t c = zx.plus_rgb[k]; colours[16 + k] = ((c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 15)) * 0x11; }
    png_start(w, h, plus ? 8 : 4, colours, plus ? 80 : 16);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const int c = shown_mixed() ? zx_mixed_pixel(fb, x, y) : zx_pixel(fb, wide ? x : x * 2, y >> wide);
            if (plus) png_row[1 + x] = (uint8_t)c;
            else if (x & 1) png_row[1 + x / 2] |= (uint8_t)c;
            else png_row[1 + x / 2] = (uint8_t)(c << 4);
        }
        png_line((plus ? w : w / 2) + 1, y == h - 1);
    }
    png_finish();
    return png_ok;
}

static bool write_printout(int lines)
{
    static const uint32_t colours[2] = { 0xD8D8DC, 0x101018 };     /* its paper was silver */
    int n;
    const uint8_t *const paper = printer_paper(&n);
    png_start(256, lines, 1, colours, 2);
    for (int y = 0; y < lines; y++) { memcpy(png_row + 1, paper + y * 32, 32); png_line(33, y == lines - 1); }
    png_finish();
    return png_ok;
}

void printout_save(void)
{
    char path[160] = "/spectrum/pictures/printout.png";
    int lines;
    printer_paper(&lines);
    if (!lines) { overlay_say("Nothing has been printed"); return; }
    f_mkdir("/spectrum");
    f_mkdir("/spectrum/pictures");
    file_new_name(path, sizeof path, ".png");
    if (file_whole(path, write_printout, lines)) { printer_tear(); overlay_say("The printout is in pictures"); }
    else overlay_say("Not saved: is the card full?");
    printf("printer: %d lines, %s\n", lines, path);
}

void picture_save(void)
{
    char path[160], name[96];
    bool ok;
    if (last_file[0]) stem_of(name, sizeof name, last_file);
    else snprintf(name, sizeof name, "%s", zx_models[machine_model].id);
    snprintf(path, sizeof path, "/spectrum/pictures/%.80s.png", name);
    f_mkdir("/spectrum");
    f_mkdir("/spectrum/pictures");
    file_new_name(path, sizeof path, ".png");
    ok = file_whole(path, write_png, 0);
    printf("picture: %s %s\n", path, ok ? "saved" : "COULD NOT BE SAVED");
    overlay_say(ok ? "Picture saved" : "No picture: is the card full?");
}

/* ---- cheats ---- */

pok_t cheats FRANK_PSRAM_BSS;

bool cheats_open(const char *path)
{
    UINT size = 0;
    uint8_t *const p = file_load(path, &size);
    bool ok;
    if (!p) return false;
    ok = pok_parse(&cheats, p, size);
    free(p);
    printf("cheats: %s, %d of them\n", path, cheats.cheats);
    return ok;
}

/* the ones that are named as the program is: beside it, or in /spectrum/pokes */
void cheats_find(const char *path)
{
    char name[300], stem[96];
    memset(&cheats, 0, sizeof cheats);
    snprintf(name, sizeof name - 4, "%s", path);
    if (strrchr(name, '.')) *strrchr(name, '.') = 0;
    strcat(name, ".pok");
    if (cheats_open(name)) return;
    stem_of(stem, sizeof stem, path);
    snprintf(name, sizeof name, "/spectrum/pokes/%s.pok", stem);
    cheats_open(name);
}

/* ---- the console ---- */

static void cmd_state(const char *a)
{
    if (away()) return;
    if (!strncmp(a, "save", 4)) state_save(atoi(a + 4));
    else if (!strncmp(a, "load", 4)) state_load(atoi(a + 4));
    else if (!strcmp(a, "back")) back_step();
    else for (int i = 0; i <= STATES; i++) printf("%d: %s\n", i, state_there(i) ? "saved" : "-");
}

static void cmd_shot(const char *a) { (void)a; if (!away()) picture_save(); }

static void cmd_poke(const char *a)
{
    unsigned address, value;
    if (away()) return;
    if (sscanf(a, "%u %u", &address, &value) == 2) { zx_poke((uint16_t)address, (uint8_t)value); history_hole(); }
    else if (sscanf(a, "%u", &address) == 1) printf("%u: %u\n", address, zx_peek((uint16_t)address));
}

void states_commands(void)
{
    frank_console_add("state", cmd_state, "[save N|load N|back]: the machine as it is, into a file; 0 is the quick one; back two seconds");
    frank_console_add("rec", cmd_rec, "[start|stop]: the game as it is played, into /spectrum/recordings");
    frank_console_add("shot", cmd_shot, "a picture into /spectrum/pictures");
    frank_console_add("poke", cmd_poke, "ADDRESS [VALUE]: a byte of the machine's memory");
}
