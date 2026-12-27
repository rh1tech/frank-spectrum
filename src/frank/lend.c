/*
 * frank-spectrum: the menus' screen in the machine's memory, and their other needs
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * 640 x 480 bytes have to be in SRAM for the display, and there is no such room beside
 * the machine: so while the menus are shown its RAM, ROM, pictures and sound queue
 * are aside in PSRAM, and their rows are the screen.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "pico/stdlib.h"
#include "ui_core.h"

enum { ROW = UI_SCREEN_W, BLOCKS = 6, EXTRA = 5 };
#if VIDEO_PIO
/* the PIO's 640 x 480 needs tables of 27 KB while it is on: the end of the sound's queue. The rows that
 * are short then are the heap's, block[EXTRA], as long as the menus are shown (frank-micro's way) */
enum { TABLES = 27 * 1024 };
static uint8_t *tables;
void *frank_video_hires_memory(size_t n) { return n <= TABLES ? tables : NULL; }
#endif

static struct { uint8_t *at; size_t size; int first, rows; } block[BLOCKS];
static uint8_t *aside;
static bool out;

static bool prepare(void)
{
    int rows = 0;
    size_t total = 0, n;
    uint8_t *const queue = sound_memory(&n);
    if (aside) return true;
    block[0].at = zx_ram[0]; block[0].size = sizeof zx_ram;
    block[1].at = buffers[0]; block[1].size = sizeof buffers;
    block[2].at = machine_rom; block[2].size = sizeof machine_rom;
    block[3].at = queue; block[3].size = n;
    block[4].at = machine_trdos; block[4].size = sizeof machine_trdos;
    for (int i = 0; i < EXTRA; i++) {
        block[i].first = rows;
        block[i].rows = (int)(block[i].size / ROW);
#if VIDEO_PIO
        if (i == 3) {
            tables = queue + n - TABLES;
            block[i].rows = (int)((n - TABLES) / ROW);
        }
#endif
        rows += block[i].rows;
        total += block[i].size;
    }
    block[EXTRA].first = rows;
    block[EXTRA].rows = rows < UI_SCREEN_H ? UI_SCREEN_H - rows : 0;
    if (block[EXTRA].rows && !VIDEO_PIO) { printf("menus: only %d rows\n", rows); return false; }
    if (!(aside = frank_psram_malloc(total))) printf("menus: no PSRAM\n");
    return aside != NULL;
}

uint8_t *__not_in_flash_func(lend_row)(int y)
{
    int i = 0;
    while (y >= block[i].first + block[i].rows) i++;
    return block[i].at + (y - block[i].first) * ROW;
}

bool lend_out(void)
{
    uint8_t *to;
    if (out) return true;
    if (!prepare()) return false;
#if VIDEO_PIO
    if (block[EXTRA].rows && !(block[EXTRA].at = frank_sram_malloc((size_t)block[EXTRA].rows * ROW))) {
        printf("menus: no SRAM for %d rows\n", block[EXTRA].rows);
        return false;
    }
    if (block[EXTRA].rows) memset(block[EXTRA].at, 0, (size_t)block[EXTRA].rows * ROW);
#endif
    sound_hold(true);
    video_show(SHOW_BLACK);
    to = aside;
    for (int i = 0; i < BLOCKS; to += block[i++].size) memcpy(to, block[i].at, block[i].size);
    for (int i = 0; i < BLOCKS; i++) memset(block[i].at, 0, block[i].size);
    out = true;
    if (video_show(SHOW_MENUS)) return true;
    printf("menus: no 640x480 on this output\n");
    lend_in();
    return false;
}

void lend_in(void)
{
    const uint8_t *from = aside;
    if (!out) return;
    video_show(SHOW_BLACK);
    for (int i = 0; i < BLOCKS; from += block[i++].size) memcpy(block[i].at, from, block[i].size);
    out = false;
#if VIDEO_PIO
    free(block[EXTRA].at);
    block[EXTRA].at = NULL;
#endif
    video_show(SHOW_PICTURE);
    sound_hold(false);
}

bool lend_is_out(void) { return out; }

bool away(void)
{
    if (out) printf("in the menus: not now\n");
    return out;
}

const uint8_t *lend_aside(const void *p)
{
    const uint8_t *const b = p;
    size_t at = 0;
    if (out) for (int i = 0; i < BLOCKS; at += block[i++].size)
        if (b >= block[i].at && b < block[i].at + block[i].size) return aside + at + (b - block[i].at);
    return b;
}

/* ---- src/ui/ui_hal.h ------------------------------------------------------------------ */

uint8_t *ui_hal_row(int y) { return lend_row(y); }

void ui_hal_wait_vblank(void)
{
    const uint32_t f = frank_video_frame_count(), t = time_us_32();
    frank_watchdog_feed();          /* a menu's loop is the main loop while it is shown */
    frank_crumb_tick();
    frank_console_poll(NULL, NULL);
    card_tick();
    while (frank_video_frame_count() == f && time_us_32() - t < 50000) tight_loop_contents();
}

void ui_hal_palette(const uint32_t *rgb)
{
    static uint8_t p[256 * 3] UI_PSRAM_BSS;
    for (int i = 0; i < 256; i++) {
        p[i * 3] = (uint8_t)(rgb[i] >> 16);
        p[i * 3 + 1] = (uint8_t)(rgb[i] >> 8);
        p[i * 3 + 2] = (uint8_t)rgb[i];
    }
#if VIDEO_ROWS
    video_menu_palette(rgb);
#endif
    frank_video_set_palette(p, 3);
}

/* lines in the firmware's own format are in 12 bit colour */
uint32_t ui_hal_quantize(uint32_t c) { return (c >> 4 & 0x0F0F0F) * 17; }
void *ui_hal_alloc(size_t n) { return frank_psram_malloc(n); }
uint32_t ui_hal_ms(void) { return to_ms_since_boot(get_absolute_time()); }
bool ui_hal_text_crisp(void) { return !strcmp(frank_video_backend(), "composite") || !strcmp(frank_video_backend(), "cvbs") || !strcmp(frank_video_backend(), "tv"); }

static uint8_t held[32], typed[16];
static unsigned typed_w, typed_r;
static int last_device;             /* a button was last pressed on: 0 none, 1 a pad, 2 a keyboard */

static bool is_held(uint8_t k) { return held[k >> 3] >> (k & 7) & 1; }

static void pump(void)
{
    uint8_t k;
    bool down;
    while (keys_menu_event(&k, &down)) {
        if (down) {
            held[k >> 3] |= (uint8_t)(1u << (k & 7));
            if (typed_w - typed_r < sizeof typed) typed[typed_w++ % sizeof typed] = k;
            last_device = 2;
        } else held[k >> 3] &= (uint8_t)~(1u << (k & 7));
    }
}

bool ui_hal_kbd_hints(void) { return last_device ? last_device == 2 : frank_input_keyboard() != FRANK_KBD_NONE; }

uint32_t ui_hal_buttons(void)
{
    static const struct { uint8_t key; uint16_t button; } keys[] = {
        { 0x52, UI_BTN_UP }, { 0x51, UI_BTN_DOWN }, { 0x50, UI_BTN_LEFT }, { 0x4F, UI_BTN_RIGHT },
        { 0x28, UI_BTN_A }, { 0x58, UI_BTN_A }, { 0x29, UI_BTN_B }, { 0x2A, UI_BTN_B }, { 0x2B, UI_BTN_SELECT },
        { 0x4B, UI_BTN_L }, { 0x4E, UI_BTN_R }, { 0x45, UI_BTN_MENU }, { 0x44, UI_BTN_FILES }, { 0x49, UI_BTN_X } };
    static const struct { uint32_t pad; uint16_t button; } pads[] = {
        { FRANK_PAD_UP, UI_BTN_UP }, { FRANK_PAD_DOWN, UI_BTN_DOWN }, { FRANK_PAD_LEFT, UI_BTN_LEFT }, { FRANK_PAD_RIGHT, UI_BTN_RIGHT },
        { FRANK_PAD_SOUTH, UI_BTN_A }, { FRANK_PAD_EAST, UI_BTN_B }, { FRANK_PAD_WEST, UI_BTN_X }, { FRANK_PAD_START, UI_BTN_START },
        { FRANK_PAD_SELECT, UI_BTN_SELECT }, { FRANK_PAD_L1, UI_BTN_L }, { FRANK_PAD_R1, UI_BTN_R }, { FRANK_PAD_HOME, UI_BTN_MENU } };
    static uint32_t before;
    uint32_t b = 0, p;
    int8_t stick[4];

    pump();
    p = frank_input_pad(0) | frank_input_pad(1);
    frank_input_pad_axes(0, stick);
    p |= (stick[1] < -64 ? FRANK_PAD_UP : 0) | (stick[1] > 64 ? FRANK_PAD_DOWN : 0) | (stick[0] < -64 ? FRANK_PAD_LEFT : 0)
         | (stick[0] > 64 ? FRANK_PAD_RIGHT : 0);
    for (unsigned i = 0; i < count_of(keys); i++) if (is_held(keys[i].key)) b |= keys[i].button;
    for (unsigned i = 0; i < count_of(pads); i++) if (p & pads[i].pad) b |= pads[i].button;
    if ((p & FRANK_PAD_SELECT) && (p & FRANK_PAD_START)) b |= UI_BTN_MENU;
    if (p & ~before) last_device = 1;
    before = p;
    return b;
}

static int next_typed(void) { return typed_r == typed_w ? 0 : typed[typed_r++ % sizeof typed]; }

int ui_hal_key_pressed(void) { pump(); return next_typed(); }

int ui_hal_char(void)
{
    int k;
    while ((k = next_typed())) {
        if (k >= 0x04 && k <= 0x1D) return 'a' + k - 0x04;
        if (k >= 0x1E && k <= 0x26) return '1' + k - 0x1E;
        if (k == 0x27) return '0';
        if (k == 0x2C) return ' ';
    }
    return 0;
}

/* a US keyboard */
int ui_hal_text(void)
{
    static const char plain[] = "\r\x1b\b\t -=[]\\#;'`,./", shifted[] = "\r\x1b\b\t _+{}|~:\"~<>?", top[] = "!@#$%^&*()";
    const bool shift = is_held(0xE1) || is_held(0xE5);
    const int k = next_typed();
    if (k >= 0x04 && k <= 0x1D) return (shift ? 'A' : 'a') + k - 0x04;
    if (k >= 0x1E && k <= 0x27) return shift ? top[k - 0x1E] : k == 0x27 ? '0' : '1' + k - 0x1E;
    if (k >= 0x28 && k <= 0x38) return (shift ? shifted : plain)[k - 0x28];
    return k == 0x58 ? '\r' : 0;
}

void ui_hal_reset_keys(void)
{
    memset(held, 0, sizeof held);
    typed_r = typed_w = 0;
}
