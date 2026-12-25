/*
 * frank-spectrum — cards over the paused machine (see ingame.h)
 *
 * The paused picture fills the screen at 2x, every other pixel black (an old
 * TV's dimmed picture), in its own colours. Over it a black card with the
 * case's stripes across its corner; what is chosen is in cyan.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "ingame.h"

#include <stdio.h>
#include <string.h>

#include "ui_core.h"

#define CARD_W 380
#define CARD_X card_x
#define ITEM_H 29
#define TOP_H 92
#define ROWS 11   /* more are scrolled */

static const uint8_t *paused, *behind;
static bool shown;
static int card_x = (640 - CARD_W) / 2;   /* to the left, if there is a picture to be seen */

static void draw_backdrop(const uint8_t *shot) {
    behind = shot;
    for (int y = 0; y < 480; y++) {
        uint8_t *d = ui_bg + y * GFX_W;
        const uint8_t *s = shot + (y / 2) * SHOT_W;
        for (int x = 0; x < 640; x++) d[x] = (x + y) & 1 ? C_BLACK : (uint8_t)(ZX_BASE + (s[x / 2] & 15));
    }
}

void card_open(const uint8_t *shot) {
    paused = shot;
    shown = false;
    theme_load_palette();
    draw_backdrop(shot);
}

void card_close(void) {
    if (shown) ui_fade_out(8);
    shown = false;
}

/* the empty card for so many lines; the y of the first one */
static int frame(const char *title, const char *sub, int lines, const char *a, const char *esc) {
    const int h = TOP_H + lines * ITEM_H + 40, y0 = (480 - h) / 2;
    char line[64];
    memcpy(ui_back, ui_bg, GFX_W * GFX_H);
    gfx_target(ui_back);
    gfx_fill(CARD_X - 2, y0 - 2, CARD_W + 4, h + 4, C_GREY_DARK);
    gfx_fill(CARD_X, y0, CARD_W, h, C_BG);
    pix_draw(CARD_X + 26, y0 + 20, title, 3, RAMP_TEXT + 15, NULL, -1, true);
    theme_draw_stripes(CARD_X + CARD_W - 84, y0, 12, 60, 22);
    if (sub) text_draw_fit(&font_bold, CARD_X + 26, y0 + 75, CARD_W - 52, sub, RAMP_MUTED);
    text_level_max(10);
    text_draw(&font_small, CARD_X + 26, y0 + h - 14, ui_hint_line(line, sizeof line, a, esc), RAMP_TEXT);
    text_level_max(15);
    return y0 + TOP_H;
}

static void present(void) {
    if (shown) { ui_present(); return; }
    ui_show(0);
    ui_present();
    ui_fade_in(10);
    ui_input_flush();
    shown = true;
}

static void draw(const card_t *c, int sel, int top) {
    const int rows = c->n < ROWS ? c->n : ROWS, y0 = frame(c->title, c->sub, rows ? rows : 1, "choose", c->esc ? c->esc : "back");
    for (int i = 0; i < rows; i++) {
        const int y = y0 + i * ITEM_H, k = top + i;
        const uint8_t ramp = k == sel ? RAMP_ONSEL : RAMP_TEXT;
        char t[128], *right;
        snprintf(t, sizeof t, "%s", c->text(k));
        if ((right = strchr(t, '\t'))) *right++ = 0;
        if (k == sel) gfx_fill(CARD_X + 14, y, CARD_W - 28, ITEM_H - 3, C_ACCENT);
        const int w = right ? text_width(&font_body, right, -1) : 0;
        text_draw_fit(&font_body, CARD_X + 26, y + 18, CARD_W - 52 - (w ? w + 12 : 0), t, ramp);
        if (right) text_draw(&font_body, CARD_X + CARD_W - 26 - w, y + 18, right, k == sel ? RAMP_ONSEL : RAMP_MUTED);
    }
    if (c->n > rows) {                       /* where in the list this is */
        const int h = rows * ITEM_H - 3, bar = h * rows / c->n < 12 ? 12 : h * rows / c->n;
        gfx_fill(CARD_X + CARD_W - 9, y0, 3, h, C_DIVIDER);
        gfx_fill(CARD_X + CARD_W - 9, y0 + (h - bar) * top / (c->n - rows), 3, bar, C_GREY);
    }
}

int card_run(const card_t *c, int sel) {
    int top = 0, was = -1;
    card_x = c->shot ? 16 : (640 - CARD_W) / 2;
    if (sel >= c->n) sel = c->n - 1;
    if (sel < 0) sel = 0;
    for (;;) {
        if (was != sel || ui_hints_stale()) {
            if (sel < top) top = sel;
            if (sel >= top + ROWS) top = sel - ROWS + 1;
            const uint8_t *const s = c->shot && c->n ? c->shot(sel) : NULL;
            if (s || behind != paused) draw_backdrop(s ? s : paused);
            draw(c, sel, top);
            present();
            was = sel;
        }
        const uint32_t in = ui_input(NULL);
        if (!in) {
            ui_hal_wait_vblank();
            continue;
        }
        if ((in & UI_BTN_A) && c->n) return sel;
        if (in & UI_BTN_B) return CARD_BACK;
        if (in & (UI_BTN_START | UI_BTN_MENU)) return CARD_QUIT;
        if (in & UI_BTN_FILES) return CARD_FILES;
        if (!c->n) continue;
        if (in & UI_BTN_UP) sel = (sel + c->n - 1) % c->n;
        if (in & UI_BTN_DOWN) sel = (sel + 1) % c->n;
        if (in & (UI_BTN_L | UI_BTN_LEFT)) sel = sel > ROWS ? sel - ROWS : 0;
        if (in & (UI_BTN_R | UI_BTN_RIGHT)) sel = sel + ROWS < c->n ? sel + ROWS : c->n - 1;
    }
}

void card_show(const card_t *c) {
    card_x = (640 - CARD_W) / 2;
    draw(c, 0, 0);
    present();
}

int card_number(const char *title, const char *sub, int value, int max) {
    int digits = 1, at, ten = 1;
    for (int m = max; m >= 10; m /= 10) digits++, ten *= 10;
    at = 0;
    card_x = (640 - CARD_W) / 2;
    for (;;) {
        const int y0 = frame(title, sub, 3, "ok", "back"), x0 = 320 - digits * 24;
        for (int i = 0, t = ten; i < digits; i++, t /= 10) {
            const char d[2] = {(char)('0' + value / t % 10), 0};
            if (i == at) gfx_fill(x0 + i * 48 - 2, y0 + 14, 44, 56, C_ACCENT);
            pix_draw(x0 + i * 48 + 4, y0 + 24, d, 4, (uint8_t)(i == at ? C_BLACK : C_WHITE), NULL, -1, true);
        }
        present();
        uint32_t in;
        int ch = 0;
        while (!(in = ui_input(NULL)) && !(ch = ui_hal_char())) ui_hal_wait_vblank();
        int step = ten;
        for (int i = 0; i < at; i++) step /= 10;
        const int digit = value / step % 10;
        int next = value;
        if (ch >= '0' && ch <= '9') {
            next = value + (ch - '0' - digit) * step;
            if (next <= max && at < digits - 1) at++;
        } else if (in & UI_BTN_UP) next = value + (digit == 9 ? -9 : 1) * step;
        else if (in & UI_BTN_DOWN) next = value + (digit ? -1 : 9) * step;
        else if (in & UI_BTN_LEFT) at = (at + digits - 1) % digits;
        else if (in & UI_BTN_RIGHT) at = (at + 1) % digits;
        else if (in & UI_BTN_A) return value;
        else if (in & UI_BTN_B) return CARD_BACK;
        else if (in & (UI_BTN_START | UI_BTN_MENU)) return CARD_QUIT;
        value = next < 0 ? 0 : next > max ? max : next;
    }
}

/* two pages of letters; X takes the last one away, L and R turn the page */
bool card_line(const char *title, const char *sub, char *s, int size) {
    enum { ACROSS = 13, DOWN = 4 };
    static const char *const pages[2] = {"abcdefghijklmnopqrstuvwxyz0123456789.-_:/@!?#$%&*+",
                                         "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ,;'\"()[]{}<>=^~|`\\"};
    char t[128];
    int page = 0, at = 0, n;
    snprintf(t, sizeof t, "%.*s", size - 1, s);
    n = (int)strlen(t);
    card_x = (640 - CARD_W) / 2;
    if (behind != paused) draw_backdrop(paused);
    while (ui_hal_key_pressed()) {}          /* the Enter that opened it */
    for (;;) {
        const int y0 = frame(title, sub, 7, ui_hal_kbd_hints() ? "ok" : "adds a letter", "back"), many = (int)strlen(pages[page]);
        const char *from = t;
        while (*from && text_width(&font_bold, from, -1) > CARD_W - 76) from++;
        gfx_fill(CARD_X + 26, y0 + 2, CARD_W - 52, 28, C_DIVIDER);
        text_draw(&font_bold, CARD_X + 34, y0 + 22, from, RAMP_TEXT);
        gfx_fill(CARD_X + 35 + text_width(&font_bold, from, -1), y0 + 7, 2, 18, C_ACCENT);
        if (at >= many) at = many - 1;
        for (int i = 0; i < many; i++) {
            const char c[2] = {pages[page][i], 0};
            const int x = CARD_X + 27 + i % ACROSS * 25, y = y0 + 44 + i / ACROSS * 28;
            if (i == at) gfx_fill(x, y, 24, 26, C_ACCENT);
            text_draw(&font_bold, x + 12 - text_width(&font_bold, c, -1) / 2, y + 18, c[0] == ' ' ? "\xC2\xB7" : c, i == at ? RAMP_ONSEL : RAMP_TEXT);
        }
        text_draw(&font_small, CARD_X + 26, y0 + 176, ui_hal_kbd_hints() ? "Type it, or X, L and R, START on a pad" : "X: one back    L, R: capitals    START: ok", RAMP_MUTED);
        present();
        uint32_t in;
        int c = 0;
        while (!(in = ui_input(NULL)) && !(c = ui_hal_text()) && !ui_hints_stale()) ui_hal_wait_vblank();
        if (!c) c = ui_hal_text();
        bool typed = false;
        for (; c; c = ui_hal_text()) {
            typed = true;
            if (c == '\r') goto ok;
            if (c == 27) return false;
            if (c == '\b') { if (n) t[--n] = 0; }
            else if (c >= ' ' && n < size - 1) t[n++] = (char)c, t[n] = 0;
        }
        if (typed) continue;                 /* the same key is a button too */
        if (in & UI_BTN_START) goto ok;
        if (in & (UI_BTN_B | UI_BTN_MENU)) return false;
        if (in & UI_BTN_X) { if (n) t[--n] = 0; }
        if ((in & UI_BTN_A) && n < size - 1) t[n++] = pages[page][at], t[n] = 0;
        if (in & (UI_BTN_L | UI_BTN_R)) page = !page;
        if (in & UI_BTN_LEFT) at = (at + many - 1) % many;
        if (in & UI_BTN_RIGHT) at = (at + 1) % many;
        if (in & UI_BTN_UP) at = at >= ACROSS ? at - ACROSS : at;
        if (in & UI_BTN_DOWN) at = at + ACROSS < many ? at + ACROSS : at;
    }
ok:
    snprintf(s, (size_t)size, "%s", t);
    return true;
}
