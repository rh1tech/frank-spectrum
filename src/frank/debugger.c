/*
 * frank-spectrum: the debugger's page over the picture, and its keys
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "aytune.h"
#include "beam.h"
#include "debug.h"
#include "frank/input.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "history.h"
#include "pico/stdlib.h"
#include "rzx.h"
#include "tape.h"

static char rows[DEBUG_ROWS][DEBUG_COLUMNS + 1] FRANK_PSRAM_BSS;
static uint16_t memory = 0x5C00;            /* the system variables */
static const char *news;                    /* once, below the page */

/* the key that has just gone down, or 0 */
static uint8_t key(void)
{
    static uint32_t before;
    uint32_t pad;
    uint8_t k;
    bool down;
    frank_watchdog_feed();
    frank_crumb_tick();
    frank_console_poll(NULL, NULL);
    frank_input_poll();
    while (keys_menu_event(&k, &down)) if (down) return k;
    pad = frank_input_pad(0);
    k = pad & ~before & FRANK_PAD_SOUTH ? 0x16 : pad & ~before & FRANK_PAD_EAST ? 0x29 : 0;     /* A a step, B on */
    before = pad;
    return k;
}

static void draw(bool page)
{
    uint8_t *const to = buffers[zx.fb == buffers[0]];
    video_unmix(to);
    memcpy(to, zx.fb, ZX_FB);
    if (page) overlay_page(to, rows, 6);
    shown = to;
}

static void page(const char *asks, unsigned typed)
{
    debug_text(rows, memory);
    if (asks) snprintf(rows[26], sizeof rows[26], "%s #%04X_  ENTER", asks, typed);
    else {
        if (news) snprintf(rows[25], sizeof rows[25], "%s", news);
        else snprintf(rows[25], sizeof rows[25], "Back: left  Prev.frame  Last write  Unto");
        snprintf(rows[26], sizeof rows[26], "Step Over Return Frame Go  Breakpoint");
        snprintf(rows[27], sizeof rows[27], "Memory up down  V:picture  T:beam");
    }
    draw(true);
}

/* the picture with the beam, and what the frame has done until it came there */
static void beam(void)
{
    static uint8_t trace[80000] FRANK_PSRAM_BSS;
    static const char *const names[] = { "", "CPU held", "screen", "border", "sound", "paging" };
    uint8_t *const to = buffers[zx.fb == buffers[0]];
    const int t = debug_part() ? zx.t : (int)zx.frame_t, line_t = zx.model->line_t;
    unsigned n[8];
    char s[48];
    int x = 16;
    if (!history_trace(trace)) { news = "Nothing is known of this frame"; page(NULL, 0); return; }
    video_unmix(to);
    memcpy(to, zx.fb, ZX_FB);
    beam_draw(to, trace, t);
    beam_count(trace, n);
    for (int i = TRACE_HELD; i <= TRACE_PAGE; i++) { overlay_text(to, x, 242, names[i], beam_colour(i)); x += ((int)strlen(names[i]) + 1) * 8; }
    snprintf(s, sizeof s, "T %5d  line %3d + %3d  held %5u", t, t / line_t, t % line_t, n[TRACE_HELD]);
    overlay_text(to, 16, 254, s, 15);
    shown = to;
}

static bool search_on(void)
{
    static int k;
    snprintf(rows[25], sizeof rows[25], "Looking back%.*s  Esc stops", 1 + (k++ >> 2 & 7), "........");
    draw(true);
    return key() != 0x29;
}

/* four digits; -1: Esc */
static int address(const char *asks)
{
    unsigned v = 0;
    for (;;) {
        int digit = -1;
        uint8_t k;
        page(asks, v);
        while (!(k = key())) sleep_ms(5);
        if (k == 0x28 || k == 0x58) return (int)v;
        if (k == 0x29) return -1;
        if (k == 0x2A) v >>= 4;
        if (k >= 0x04 && k <= 0x09) digit = k - 0x04 + 10;
        else if (k >= 0x1E && k <= 0x26) digit = k - 0x1E + 1;
        else if (k == 0x27) digit = 0;
        if (digit >= 0) v = (v << 4 | (unsigned)digit) & 0xFFFF;
    }
}

void debugger_run(bool from_picture)
{
    bool picture = false, beams = false;
    if (rzx_active() || aytune_active()) { overlay_say("Not while that plays"); return; }
    sound_hold(true);
    if (from_picture) { video_unmix(zx.fb); video_unmix(shown); memcpy(zx.fb, shown, ZX_FB); }
    for (;;) {
        int how = -1, a;
        uint8_t k;
        if (picture) draw(false);
        else if (beams) beam();
        else page(NULL, 0);
        news = NULL;
        while (!(k = key())) sleep_ms(5);
        picture = false;
        switch (k) {
        case 0x16: case 0x40: case 0x4F: how = DEBUG_STEP; break;   /* S, F7, right */
        case 0x50: if (!history_step()) news = "Nothing is known before this"; break;    /* left */
        case 0x13: if (!history_frame()) news = "Nothing is known before this"; break;   /* P */
        case 0x0F:                                                  /* L */
            if ((a = address("Who wrote to")) >= 0) {
                const uint16_t to = (uint16_t)a;
                beams = false;
                memory = (uint16_t)(to & ~7);
                news = history_find(&to, 1, false, search_on) ? "This writes to it" : "Nobody, as far as is known";
            }
            break;
        case 0x18:                                                  /* U */
            news = !debug_breaks ? "First a breakpoint" : history_find(debug_break, debug_breaks, true, search_on) ? "It was here before" : "It was not there, as far as is known";
            break;
        case 0x17: beams = !beams; break;                           /* T */
        case 0x12: case 0x41: how = DEBUG_OVER; break;              /* O, F8 */
        case 0x15: how = DEBUG_OUT; break;                          /* R */
        case 0x09: how = DEBUG_FRAME; break;                        /* F */
        case 0x0A: case 0x3D: case 0x29: how = DEBUG_GO; break;     /* G, F4, Esc */
        case 0x05: if ((a = address("Breakpoint at")) >= 0) debug_toggle((uint16_t)a); break;
        case 0x10: if ((a = address("Memory from")) >= 0) memory = (uint16_t)a; break;
        case 0x19: picture = true; break;
        case 0x52: memory -= 8; break;
        case 0x51: memory += 8; break;
        case 0x4B: memory -= 48; break;
        case 0x4E: memory += 48; break;
        default: break;
        }
        if (how < 0) continue;
        debug_go(how);
        if (how == DEBUG_GO) break;
        /* until it stops, or a key says so: the frames in between are not timed */
        while (history_debug_frame()) { history_tick(machine_model); if (key()) debug_go(DEBUG_STEP); }
    }
    memset(zx.keys, 0x1F, sizeof zx.keys);
    keys_forget();
    tape_play(tape_playing());              /* its time is another now */
    sound_hold(false);
}

static void cmd_dbg(const char *a)
{
    if (away()) return;
    if (!strncmp(a, "break ", 6)) printf("break: %s\n", debug_toggle((uint16_t)strtol(a + 6, NULL, 0)) ? "on" : "off");
    else {
        if (*a) memory = (uint16_t)strtol(a, NULL, 0);
        debug_text(rows, memory);
        for (int i = 0; i < DEBUG_ROWS; i++) if (rows[i][0]) printf("%s\n", rows[i]);
    }
}

void debugger_commands(void)
{
    frank_console_add("dbg", cmd_dbg, "[ADDRESS | break ADDRESS]: the debugger's page, with memory from there; a breakpoint on or off. F4 opens it");
}
