/*
 * frank-spectrum: /spectrum/settings.ini, lines of key=value
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "frank/audio.h"

#define PATH "/spectrum/settings.ini"

config_t cfg;

static const char *const displays[] = { "720x576@50", "640x480@50", "640x480@60" };
static const char *const colours[] = { "normal", "bright", "grey" };
static const char *const stereo[] = { "mono", "abc", "acb" };
static const char *const joysticks[] = { "kempston", "sinclair1", "sinclair2", "cursor", "qaop", "keys" };
static const char *const turbosounds[] = { "0", "1", "fm" };
static const char *const carts[] = { "none", "divmmc", "multiface", "interface1" };
static const char *const tubes[] = { "off", "scanlines", "pal" };
static const char *const nets[] = { "off", "wire", "wifi" };
const char *const card_pins[CARD_PINS] = { "socket", "none", "0/1", "2/3", "4/5", "6/7", "8/9", "10/11", "12/13", "14/15", "16/17", "18/19", "20/21", "22/23",
    "24/25", "26/27", "28/29", "30/31", "32/33", "34/35", "36/37", "38/39", "40/41", "42/43", "44/45", "46/47" };
static const char *const gigas[] = { "off", "auto", "on" };
static const char *const dacs[] = { "off", "clones", "on" };
static const char *const outputs[] = { "board", "i2s", "pwm", "hdmi", "speaker", "headphones", "hat" };

/* a card may go from an HDMI build to a VGA one: each has its own display, and keeps the other's */
#if FRANK_VIDEO_OUT_VGA
#define HDMI_DISPLAY cfg.display_other
#define VGA_DISPLAY cfg.display
#else
#define HDMI_DISPLAY cfg.display
#define VGA_DISPLAY cfg.display_other
#endif

/* names: what the values 0 to max are called; NULL: they are numbers */
static const struct { const char *key; int *value; int max, usual; const char *const *names; } keys[] = {
    { "issue2", &cfg.issue2, 1, 0, NULL }, { "late", &cfg.late, 1, 0, NULL },
    { "display", &HDMI_DISPLAY, DISPLAYS - 1, DISPLAY_576, displays }, { "display_vga", &VGA_DISPLAY, DISPLAYS - 1, DISPLAY_480_60, displays },
    { "colours", &cfg.colours, COLOURS - 1, 0, colours },
    { "audio", &cfg.audio, FRANK_AUDIO_HAT, 0, outputs }, { "volume", &cfg.volume, 16, 16, NULL },
    { "stereo", &cfg.stereo, 2, SOUND_ACB, stereo }, { "turbosound", &cfg.turbosound, 2, TS_FM, turbosounds },
    { "dac", &cfg.dac, 2, DAC_CLONES, dacs }, { "saa1099", &cfg.saa, 1, 0, NULL }, { "general_sound", &cfg.gs, 2, 0, NULL },
    { "mouse", &cfg.mouse, 1, 1, NULL }, { "ulaplus", &cfg.plus, 1, 0, NULL }, { "printer", &cfg.printer, 1, 1, NULL },
    { "expansion", &cfg.cart, CARTS - 1, 0, carts }, { "gigascreen", &cfg.giga, 2, GIGA_AUTO, gigas },
    { "joystick", &cfg.joystick, JOY_KINDS - 1, 0, joysticks }, { "arrows_joystick", &cfg.arrows, 1, 0, NULL },
    { "fast_tape", &cfg.fast_tape, 1, 1, NULL }, { "save_disks", &cfg.save_disks, 1, 1, NULL },
    { "go_back", &cfg.go_back, 1, 1, NULL }, { "run_ahead", &cfg.ahead, 1, 0, NULL }, { "tube", &cfg.tube, 2, TUBE_OFF, tubes },
    { "netcard", &cfg.wifi, 1, 0, NULL }, { "zifi", &cfg.zifi, 1, 1, NULL }, { "net_clock", &cfg.net_clock, 1, 1, NULL }, { "time_zone", &cfg.zone, ZONES - 1, ZONE_UTC, NULL },
    { "zx_net", &cfg.net, NETS - 1, NET_OFF, nets }, { "card_pins", &cfg.card, CARD_PINS - 1, 0, card_pins }, { "cassette", &cfg.cassette, 1, 0, NULL },
    { "pad_up", &cfg.pad[PAD_UP], KEY_NAMES - 1, 31, key_names }, { "pad_down", &cfg.pad[PAD_DOWN], KEY_NAMES - 1, 15, key_names },
    { "pad_left", &cfg.pad[PAD_LEFT], KEY_NAMES - 1, 29, key_names }, { "pad_right", &cfg.pad[PAD_RIGHT], KEY_NAMES - 1, 30, key_names },
    { "pad_fire", &cfg.pad[PAD_FIRE], KEY_NAMES - 1, 2, key_names }, { "pad_x", &cfg.pad[PAD_X], KEY_NAMES - 1, 0, key_names },
    { "pad_y", &cfg.pad[PAD_Y], KEY_NAMES - 1, 2, key_names }, { "pad_l", &cfg.pad[PAD_L], KEY_NAMES - 1, 6, key_names },
    { "pad_r", &cfg.pad[PAD_R], KEY_NAMES - 1, 5, key_names }, { "pad_start", &cfg.pad[PAD_START], KEY_NAMES - 1, 1, key_names },
    { "welcome", &cfg.welcome, 1, 1, NULL }, { "drive", &cfg.drive, 3, 0, NULL },
};
enum { KEYS = sizeof keys / sizeof keys[0] };

static void take(const char *key, const char *v)
{
    if (!strcmp(key, "model")) { for (int i = 0; i < ZX_MODELS; i++) if (!strcmp(v, zx_models[i].id)) cfg.model = i; }
    else if (!strcmp(key, "dir")) { if (*v == '/') snprintf(cfg.dir, sizeof cfg.dir, "%s", v); }
    else if (!strcmp(key, "autostart")) snprintf(cfg.autostart, sizeof cfg.autostart, "%s", v);
    else if (!strcmp(key, "net_server")) snprintf(cfg.net_server, sizeof cfg.net_server, "%s", v);
    else if (!strcmp(key, "net_room")) { if (*v) snprintf(cfg.net_room, sizeof cfg.net_room, "%s", v); }
    else for (int i = 0; i < KEYS; i++) if (!strcmp(key, keys[i].key)) {
        int n = -1;
        if (!keys[i].names) n = atoi(v);
        else for (int j = 0; j <= keys[i].max; j++) if (!strcmp(v, keys[i].names[j])) n = j;
        if (n >= 0 && n <= keys[i].max) *keys[i].value = n;
    }
}

void config_set(const char *key, const char *value) { take(key, value); }

/* key=value, as in the file */
void config_print(const char *key)
{
    if (!*key || !strcmp(key, "model")) printf("model=%s\n", zx_models[cfg.model].id);
    if (!*key || !strcmp(key, "net_server")) printf("net_server=%s\n", cfg.net_server);
    if (!*key || !strcmp(key, "net_room")) printf("net_room=%s\n", cfg.net_room);
    for (int i = 0; i < KEYS; i++) {
        if (*key && strcmp(key, keys[i].key)) continue;
        if (keys[i].names) printf("%s=%s\n", keys[i].key, keys[i].names[*keys[i].value]);
        else printf("%s=%d\n", keys[i].key, *keys[i].value);
    }
}

void config_load(void)
{
    FIL f;
    char line[300];
    memset(&cfg, 0, sizeof cfg);
    cfg.model = ZX_128;
    for (int i = 0; i < KEYS; i++) *keys[i].value = keys[i].usual;
    snprintf(cfg.dir, sizeof cfg.dir, "/ZX");
    snprintf(cfg.net_room, sizeof cfg.net_room, "spectrum");
    if (f_open(&f, PATH, FA_READ) != FR_OK) return;
    while (f_gets(line, sizeof line, &f)) {
        char *const eq = strchr(line, '=');
        line[strcspn(line, "\r\n")] = 0;
        if (!eq) continue;
        *eq = 0;
        take(line, eq + 1);
    }
    f_close(&f);
}

bool config_save(void)
{
    FIL f;
    bool ok = true;
    f_mkdir("/spectrum");
    if (f_open(&f, PATH, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) { printf("settings: cannot write %s\n", PATH); return false; }
    f_printf(&f, "model=%s\n", zx_models[cfg.model].id);
    for (int i = 0; i < KEYS; i++) {
        if (keys[i].names) ok &= f_printf(&f, "%s=%s\n", keys[i].key, keys[i].names[*keys[i].value]) > 0;
        else ok &= f_printf(&f, "%s=%d\n", keys[i].key, *keys[i].value) > 0;
    }
    ok &= f_printf(&f, "net_server=%s\nnet_room=%s\ndir=%s\nautostart=%s\n", cfg.net_server, cfg.net_room, cfg.dir, cfg.autostart) > 0;
    return f_close(&f) == FR_OK && ok;
}
