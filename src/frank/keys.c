/*
 * frank-spectrum: keyboards, pads and the console's keys, into the machine or the menus
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "frank/input.h"
#include "pico/time.h"
#include "frank/platform.h"
#include "tape.h"

enum { CS = 0x00, SS = 0x71, NONE = 0xFF, KEY_F5 = 0x3E, KEY_F7 = 0x40, KEY_F8 = 0x41, KEY_F9 = 0x42, KEY_F10 = 0x43,
       KEY_F11 = 0x44, KEY_F12 = 0x45, KEY_PRINT = 0x46 };

static uint8_t held[256 / 8];

const char *const key_names[KEY_NAMES] = { "-", "Enter", "Space", "Caps Shift", "Symbol Shift", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z" };
static const uint8_t key_codes[KEY_NAMES] = { NONE, 0x60, 0x70, CS, SS, 0x40, 0x30, 0x31, 0x32, 0x33, 0x34, 0x44, 0x43, 0x42, 0x41,
    0x10, 0x74, 0x03, 0x12, 0x22, 0x13, 0x14, 0x64, 0x52, 0x63, 0x62, 0x61, 0x72, 0x73, 0x51, 0x50, 0x20, 0x23, 0x11, 0x24, 0x53, 0x04, 0x21, 0x02, 0x54, 0x01 };

/* ---- events: the keyboards', and those of ~C key~ ---- */

static struct { uint8_t key; bool down; } injected[64];
static unsigned in_w, in_r;

static bool next_event(uint8_t *key, bool *down)
{
    static uint32_t at;
    frank_key_t e;
    if (frank_input_key(&e)) { *key = e.key; *down = e.down; return true; }
    /* three frames between two, so that whoever looks once a frame sees them all */
    if (in_r != in_w && time_us_32() - at > 60000) {
        *key = injected[in_r % 64].key;
        *down = injected[in_r++ % 64].down;
        at = time_us_32();
        return true;
    }
    return false;
}

bool keys_menu_event(uint8_t *hid, bool *down)
{
    frank_input_poll();
    return next_event(hid, down);
}

void keys_forget(void) { memset(held, 0, sizeof held); }

/* ---- the Spectrum's ---- */

/* one or two keys of the Spectrum's for a HID usage code: row << 4 | bit */
static void keys_for(uint8_t hid, uint8_t two[2])
{
    static const uint8_t letters[26] = { 0x10, 0x74, 0x03, 0x12, 0x22, 0x13, 0x14, 0x64, 0x52, 0x63, 0x62, 0x61, 0x72,
                                         0x73, 0x51, 0x50, 0x20, 0x23, 0x11, 0x24, 0x53, 0x04, 0x21, 0x02, 0x54, 0x01 };
    static const uint8_t digits[10] = { 0x30, 0x31, 0x32, 0x33, 0x34, 0x44, 0x43, 0x42, 0x41, 0x40 };
    two[0] = two[1] = NONE;
    if (hid >= 0x04 && hid <= 0x1D) { two[0] = letters[hid - 0x04]; return; }
    if (hid >= 0x1E && hid <= 0x27) { two[0] = digits[hid - 0x1E]; return; }
    switch (hid) {
    case 0x28: case 0x58: two[0] = 0x60; break;                         /* ENTER */
    case 0x2C: two[0] = 0x70; break;                                    /* SPACE */
    case 0xE1: case 0xE5: two[0] = CS; break;
    case 0xE0: case 0xE4: case 0xE2: case 0xE6: two[0] = SS; break;
    case 0x2A: two[0] = CS; two[1] = 0x40; break;                       /* DELETE: CS 0 */
    case 0x29: two[0] = CS; two[1] = 0x70; break;                       /* BREAK: CS SPACE */
    case 0x2B: two[0] = CS; two[1] = SS; break;                         /* extended mode */
    case 0x39: two[0] = CS; two[1] = 0x31; break;                       /* CAPS LOCK: CS 2 */
    case 0x50: two[0] = CS; two[1] = 0x34; break;                       /* the arrows: CS 5 6 7 8 */
    case 0x51: two[0] = CS; two[1] = 0x44; break;
    case 0x52: two[0] = CS; two[1] = 0x43; break;
    case 0x4F: two[0] = CS; two[1] = 0x42; break;
    case 0x36: two[0] = SS; two[1] = 0x73; break;                       /* , */
    case 0x37: two[0] = SS; two[1] = 0x72; break;                       /* . */
    case 0x33: two[0] = SS; two[1] = 0x51; break;                       /* ; */
    case 0x34: two[0] = SS; two[1] = 0x50; break;                       /* " */
    case 0x38: two[0] = SS; two[1] = 0x04; break;                       /* / */
    case 0x2D: two[0] = SS; two[1] = 0x63; break;                       /* - */
    case 0x2E: two[0] = SS; two[1] = 0x61; break;                       /* = */
    default: break;
    }
}

static void press(uint8_t k) { if (k != NONE) zx.keys[k >> 4] &= (uint8_t)~(1 << (k & 15)); }

/* a joystick's directions and fire as its kind has them; bits as a Kempston's: right, left, down, up, fire */
static void joystick(int kind, unsigned bits)
{
    static const uint8_t keys[JOY_KINDS][5] = { [JOY_SINCLAIR1] = { 0x43, 0x44, 0x42, 0x41, 0x40 },
        [JOY_SINCLAIR2] = { 0x31, 0x30, 0x32, 0x33, 0x34 }, [JOY_CURSOR] = { 0x42, 0x34, 0x44, 0x43, 0x40 },
        [JOY_QAOP] = { 0x50, 0x51, 0x10, 0x20, 0x70 } };
    static const uint8_t own[5] = { PAD_RIGHT, PAD_LEFT, PAD_DOWN, PAD_UP, PAD_FIRE };
    if (kind == JOY_KEMPSTON) zx.kempston = (uint8_t)bits;
    else for (int i = 0; i < 5; i++) if (bits >> i & 1) press(kind == JOY_KEYS ? key_codes[cfg.pad[own[i]]] : keys[kind][i]);
}

static unsigned stick(uint32_t p)
{
    return (p & FRANK_PAD_RIGHT ? 1 : 0) | (p & FRANK_PAD_LEFT ? 2 : 0) | (p & FRANK_PAD_DOWN ? 4 : 0) | (p & FRANK_PAD_UP ? 8 : 0)
           | (p & (FRANK_PAD_SOUTH | FRANK_PAD_EAST) ? 16 : 0);
}

/* ---- text typed in ---- */

static char typed[64];
static int typed_at = -1, typed_frame, typed_wait;
static bool typed_play;

/* ^x with SYMBOL SHIFT, _x with CAPS SHIFT, ` is both, / is ENTER, @ a second's rest,
 * | until the 48K ROM waits for a key, half a minute at most */
void keys_type(const char *text, bool then_play)
{
    snprintf(typed, sizeof typed, "%s", text);
    typed_at = typed_frame = typed_wait = 0;
    typed_play = then_play;
}

static void press_typed(void)
{
    static const char rows[8][6] = { "\1zxcv", "asdfg", "qwert", "12345", "09876", "poiuy", "/lkjh", " \2mnb" };
    int shift = -1, c;

    if (typed_at < 0) return;
    if (typed_wait) { typed_wait--; return; }
    if (typed[typed_at] == '^') shift = SS;
    else if (typed[typed_at] == '_') shift = CS;
    c = typed[typed_at + (shift >= 0)];
    if (!c) {
        typed_at = -1;
        if (typed_play) tape_play(true);
        return;
    }
    if (c == '@') { typed_wait = 50; typed_at++; return; }
    if (c == '|') {
        static int asks;
        const unsigned pc = zx.cpu.pc.w;
        asks = !zx.dos && ((pc >= 0x10A8 && pc < 0x10BC) || (pc >= 0x15D4 && pc < 0x1634)) ? asks + 1 : 0;
        if (asks == 5 || ++typed_frame == 1500) { asks = typed_frame = 0; typed_at++; }
        return;
    }
    if (typed_frame < 5) {
        if (c == '`') press(CS), press(SS);
        for (int i = 0; i < 40; i++) if (rows[i / 5][i % 5] == c) press((uint8_t)(i / 5 << 4 | i % 5));
        if (shift >= 0) press((uint8_t)shift);
    }
    if (++typed_frame == 12) {
        typed_frame = 0;
        typed_at += shift >= 0 ? 2 : 1;
    }
}

/* the buttons that are keys, and SELECT alone: the keyboard on the screen, which then has the pad */
static unsigned pad_keys(uint32_t *pad)
{
    static const struct { uint32_t button; uint8_t what; } buttons[] = { { FRANK_PAD_WEST, PAD_X }, { FRANK_PAD_NORTH, PAD_Y },
        { FRANK_PAD_L1, PAD_L }, { FRANK_PAD_R1, PAD_R }, { FRANK_PAD_START, PAD_START } };
    static const struct { uint32_t button; uint8_t what; } over[] = { { FRANK_PAD_UP, OVER_UP }, { FRANK_PAD_DOWN, OVER_DOWN }, { FRANK_PAD_LEFT, OVER_LEFT },
        { FRANK_PAD_RIGHT, OVER_RIGHT }, { FRANK_PAD_SOUTH, OVER_PRESS }, { FRANK_PAD_WEST, OVER_CAPS }, { FRANK_PAD_EAST, OVER_SYMBOL } };
    static uint32_t before;
    static bool alone;
    static uint8_t wait;
    const uint32_t p = *pad, news = p & ~before;
    unsigned want = 0;

    if (news & FRANK_PAD_SELECT) alone = true;
    if (p & ~(uint32_t)FRANK_PAD_SELECT) alone = false;
    if (before & ~p & FRANK_PAD_SELECT && alone) overlay_keyboard_show(!overlay_keyboard());
    if (overlay_keyboard()) {
        unsigned now = 0, fresh = 0;
        uint8_t keys[3];
        int n;
        for (unsigned i = 0; i < sizeof over / sizeof over[0]; i++) {
            if (p & over[i].button) now |= over[i].what;
            if (news & over[i].button) fresh |= over[i].what;
        }
        wait = news ? 18 : wait ? (uint8_t)(wait - 1) : 5;      /* a direction that is held goes on */
        if (!wait) fresh |= now & (OVER_UP | OVER_DOWN | OVER_LEFT | OVER_RIGHT);
        n = overlay_keyboard_pad(now, fresh, keys);
        while (n--) press(keys[n]);
        *pad &= FRANK_PAD_SELECT | FRANK_PAD_START | FRANK_PAD_HOME;
    } else if (!(p & FRANK_PAD_SELECT))
        for (unsigned i = 0; i < sizeof buttons / sizeof buttons[0]; i++) if (p & buttons[i].button) press(key_codes[cfg.pad[buttons[i].what]]);
    if ((p & FRANK_PAD_SELECT) && news & FRANK_PAD_L1) want |= WANT_LOAD;
    if ((p & FRANK_PAD_SELECT) && news & FRANK_PAD_R1) want |= WANT_SAVE;
    before = p;
    return want;
}

bool keys_fast(void) { return held[KEY_F10 >> 3] >> (KEY_F10 & 7) & 1; }

/* buttons from the console, eight frames each and as many without */
static uint32_t wired[16];
static unsigned wired_w, wired_r, wired_frame;
static uint32_t wired_pad(void)
{
    uint32_t p = 0;
    if (wired_r == wired_w) return 0;
    if (wired_frame < 8) p = wired[wired_r % 16];
    if (++wired_frame == 16) { wired_frame = 0; wired_r++; }
    return p;
}

static void cmd_pad(const char *a)
{
    static const struct { const char *name; uint32_t bit; } names[] = { { "up", FRANK_PAD_UP }, { "down", FRANK_PAD_DOWN }, { "left", FRANK_PAD_LEFT },
        { "right", FRANK_PAD_RIGHT }, { "a", FRANK_PAD_SOUTH }, { "b", FRANK_PAD_EAST }, { "x", FRANK_PAD_WEST }, { "y", FRANK_PAD_NORTH },
        { "l", FRANK_PAD_L1 }, { "r", FRANK_PAD_R1 }, { "select", FRANK_PAD_SELECT }, { "start", FRANK_PAD_START }, { "home", FRANK_PAD_HOME } };
    char line[128];
    snprintf(line, sizeof line, "%s", a);
    for (char *k = strtok(line, " "); k; k = strtok(NULL, " ")) {
        uint32_t bits = 0;
        for (char *p = k; p; ) {                    /* select+l */
            char *const plus = strchr(p, '+');
            if (plus) *plus = 0;
            for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) if (!strcmp(p, names[i].name)) bits |= names[i].bit;
            p = plus ? plus + 1 : NULL;
        }
        if (bits && wired_w - wired_r < 16) wired[wired_w++ % 16] = bits;
    }
    printf("pad: ok\n");
}

static void mouse(void)
{
    int dx = 0, dy = 0, wheel = 0;
    uint8_t buttons = 0;
    frank_input_mouse(&dx, &dy, &wheel, &buttons);
    zx.mouse_x = (uint8_t)(zx.mouse_x + dx);
    zx.mouse_y = (uint8_t)(zx.mouse_y + dy);        /* both upwards */
    zx.mouse_buttons = (uint8_t)((buttons & 4) | (buttons & 1) << 1 | (buttons >> 1 & 1));
}

unsigned keys_poll(void)
{
    mouse();
    static uint32_t was;
    unsigned want = 0;
    uint32_t pad, second, arrows = 0;
    int8_t axes[4];
    uint8_t key;
    bool down;

    frank_input_poll();
    while (next_event(&key, &down)) {
        if (down && key == KEY_F12) want |= WANT_MENU;
        else if (down && key == KEY_F11) want |= WANT_FILES;
        else if (down && key == KEY_F9) { tape_play(!tape_playing()); overlay_say(tape_playing() ? "The tape plays" : "The tape is stopped"); }
        else if (down && key == 0x3D) want |= WANT_DEBUGGER;       /* F4 */
        else if (down && key == 0x3F) want |= WANT_BUTTON;         /* F6 */
        else if (down && key == KEY_F5) want |= WANT_SAVE;
        else if (down && key == KEY_F8) want |= WANT_LOAD;
        else if (down && key == KEY_F7) want |= WANT_BACK;
        else if (down && key == KEY_PRINT) want |= WANT_PICTURE;
        if (down) held[key >> 3] |= (uint8_t)(1 << (key & 7));
        else held[key >> 3] &= (uint8_t)~(1 << (key & 7));
    }
    memset(zx.keys, 0x1F, sizeof zx.keys);
    zx.kempston = 0;
    for (int i = 0; i < 256; i++) if (held[i >> 3] >> (i & 7) & 1) {
        uint8_t two[2];
        if (cfg.arrows) {       /* and the right CTRL and ALT fire */
            const uint32_t bit = i == 0x4F ? FRANK_PAD_RIGHT : i == 0x50 ? FRANK_PAD_LEFT : i == 0x51 ? FRANK_PAD_DOWN
                               : i == 0x52 ? FRANK_PAD_UP : i == 0xE4 || i == 0xE6 ? FRANK_PAD_SOUTH : 0;
            arrows |= bit;
            if (bit) continue;
        }
        keys_for((uint8_t)i, two);
        press(two[0]);
        press(two[1]);
    }
    pad = frank_input_pad(0) | wired_pad();
    second = frank_input_pad(1);
    frank_input_pad_axes(0, axes);
    arrows |= (axes[0] > 64 ? FRANK_PAD_RIGHT : 0) | (axes[0] < -64 ? FRANK_PAD_LEFT : 0) | (axes[1] > 64 ? FRANK_PAD_DOWN : 0)
              | (axes[1] < -64 ? FRANK_PAD_UP : 0);
    want |= pad_keys(&pad);
    joystick(cfg.joystick, stick(pad | arrows));
    if (second) joystick(cfg.joystick == JOY_SINCLAIR1 ? JOY_SINCLAIR2 : JOY_SINCLAIR1, stick(second));
    if (((pad & FRANK_PAD_SELECT) && (pad & FRANK_PAD_START)) || (pad & FRANK_PAD_HOME)) {
        if (!was) want |= WANT_MENU;
        was = 1;
    } else was = 0;
    press_typed();
    return want;
}

/* ---- the console ---- */

static int usage(const char *name)
{
    static const struct { const char *name; uint8_t usage; } names[] = {
        { "enter", 0x28 }, { "esc", 0x29 }, { "bksp", 0x2A }, { "tab", 0x2B }, { "space", 0x2C }, { "ins", 0x49 }, { "pgup", 0x4B },
        { "pgdn", 0x4E }, { "right", 0x4F }, { "left", 0x50 }, { "down", 0x51 }, { "up", 0x52 }, { "rctrl", 0xE4 }, { "print", KEY_PRINT },
        { "-", 0x2D }, { ".", 0x37 }, { "/", 0x38 } };
    if (name[0] && !name[1]) {
        if (name[0] >= 'a' && name[0] <= 'z') return 0x04 + name[0] - 'a';
        if (name[0] >= '1' && name[0] <= '9') return 0x1E + name[0] - '1';
        if (name[0] == '0') return 0x27;
    }
    if (name[0] == 'f' && atoi(name + 1) >= 1 && atoi(name + 1) <= 12) return 0x39 + atoi(name + 1);
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) if (!strcmp(name, names[i].name)) return names[i].usage;
    return -1;
}

static void cmd_key(const char *a)
{
    char line[128];
    snprintf(line, sizeof line, "%s", a);
    for (char *k = strtok(line, " "); k; k = strtok(NULL, " ")) {
        char *const star = strchr(k, '*');
        int n = star ? atoi(star + 1) : 1, u;
        if (star) *star = 0;
        if ((u = usage(k)) < 0) { printf("key: no key %s\n", k); return; }
        for (; n-- > 0; ) for (int d = 1; d >= 0; d--) {
            if (in_w - in_r >= 64) { printf("key: too many\n"); return; }
            injected[in_w % 64].key = (uint8_t)u;
            injected[in_w++ % 64].down = d;
        }
    }
    printf("key: ok\n");
}

static void cmd_type(const char *a) { if (!away()) keys_type(a, false); }

void keys_commands(void)
{
    frank_console_add("type", cmd_type, "TEXT: press these keys; ^x with SYMBOL SHIFT, _x with CAPS, ` is both, / is ENTER");
    frank_console_add("pad", cmd_pad, "BUTTON[+BUTTON]...: a pad's: up down left right a b x y l r select start home");
    frank_console_add("key", cmd_key, "KEY[*N]...: a PC keyboard's: f11 f12 enter esc up down left right tab ins pgup a 1");
}
