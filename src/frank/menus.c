/*
 * frank-spectrum: the menus in the machine's flow, and the settings that are in them
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * While they are shown the machine's memory is the screen (lend.c): nothing of it may run or be
 * looked at. So a setting only changes cfg there, and works when the machine is back; a file
 * that was chosen is opened then.
 */
#include <stdio.h>
#include <string.h>
#include "app.h"
#include "history.h"
#include "printer.h"
#include "rzxrec.h"
#include "rzx.h"
#include "browser.h"
#include "disk.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "frank/psram.h"
#include "frank/video.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "ingame.h"
#include "netcard.h"
#include "talk.h"
#include "settings_ui.h"
#include "tape.h"
#include "ui_core.h"
#include "welcome.h"
#include "zxinfo.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
extern const uint8_t rom_48[];

static const char *clocks_text(void)
{
    static char text[48];
    const unsigned sys = (unsigned)(clock_get_hz(clk_sys) / 1000000);
    const unsigned m1 = (qmi_hw->m[1].timing & QMI_M1_TIMING_CLKDIV_BITS) >> QMI_M1_TIMING_CLKDIV_LSB;
    const unsigned m0 = (qmi_hw->m[0].timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
    snprintf(text, sizeof text, "%u / %u / %u MHz", sys, m1 && frank_psram_size() ? sys / m1 : 0, m0 ? sys / m0 : 0);
    return text;
}

/* ---- the settings ---- */

static const char *models[ZX_MODELS];
static bool there[ZX_MODELS];
static const char *const issue_opts[] = { "Issue 3", "Issue 2" };
static const char *const late_opts[] = { "Early", "Late" };
#if !VIDEO_ROWS
static const char *const display_opts[] = { "720x576, 50 Hz", "640x480, 50 Hz", "640x480, 60 Hz" };
#endif
static const char *const colour_opts[] = { "Normal", "Bright", "Black and white" };
static const char *const audio_opts[] = { "Board", "I2S DAC", "PWM", "HDMI", "Speaker", "Headphones", "DAC HAT" };
static const char *const stereo_opts[] = { "Mono", "ABC", "ACB" };
static const char *const joy_opts[] = { "Kempston", "Sinclair 1", "Sinclair 2", "Cursor", "Q A O P Space", "Own keys" };

static bool model_ok(int i) { return there[i]; }
static bool is_48(void) { return cfg.model == ZX_48; }
static bool has_ula(void) { return zx_models[cfg.model].io_contended && !zx_models[cfg.model].late; }
static bool audio_ok(int v) { return frank_audio_available((frank_audio_out_t)v); }
static int get_audio(void) { return audio_ok(cfg.audio) ? cfg.audio : FRANK_AUDIO_AUTO; }
static void set_audio(int v) { cfg.audio = v; }
#if !VIDEO_ROWS
static bool display_ok(int v)
{
    static const int modes[] = { FRANK_MODE_720x576_50, FRANK_MODE_640x480_50, FRANK_MODE_640x480_60 };
    frank_timing_t t;
    return frank_video_timing(modes[v], frank_video_vb(), clock_get_hz(clk_sys) / 1000000, &t);
}
#endif
static bool own_keys(void) { return cfg.joystick == JOY_KEYS; }
static bool has_last(void) { return last_file[0]; }
static int get_autostart(void) { return last_file[0] && !strcmp(cfg.autostart, last_file); }
static void set_autostart(int v) { snprintf(cfg.autostart, sizeof cfg.autostart, "%s", v ? last_file : ""); }
static bool has_autostart(void) { return cfg.autostart[0] && !get_autostart(); }
static const char *autostart_text(void)
{
    static char text[40];
    const char *const s = strrchr(cfg.autostart, '/');
    snprintf(text, sizeof text, "%.36s", s ? s + 1 : cfg.autostart);
    return text;
}
static void no_autostart(void) { cfg.autostart[0] = 0; }
static void restart(void) { config_save(); frank_reboot_clean(false); }
static const char *drive_a(void) { return drive_text(0); }
static const char *drive_b(void) { return drive_text(1); }
static const char *drive_c(void) { return drive_text(2); }
static const char *drive_d(void) { return drive_text(3); }
static bool four_drives(void) { return !zx.model->fdc; }
static const char *version_text(void) { return "v" FW_VERSION; }

static const char *const turbo_opts[] = { "Off", "On", "With FM" };
static const char *const dac_opts[] = { "Off", "On the clones", "On" };
static const char *const gs_opts[] = { "Off", "512 KB", "2 MB" };
static const char *const cart_opts[] = { "Nothing", "divMMC", "Multiface", "Interface 1" };
#if !VIDEO_ROWS
static const char *const tube_opts[] = { "Off", "Scanlines", "PAL television" };
#endif
static const char *const giga_opts[] = { "Off", "By itself", "Always" };
static bool gs_can, cart_can[CARTS];
static bool gs_ok(int v) { return !v || gs_can; }
static bool cart_ok(int v) { return cart_can[v]; }
static const si_item_t machine[] = {
    { "Model", SI_RADIO, 0, ZX_MODELS - 1, models, .opt_ok = model_ok, .var = &cfg.model,
      .help = "It starts when the menu closes. A Scorpion or Timex needs its ROM on the card, in /spectrum." },
    { "ULA", SI_RADIO, 0, 1, issue_opts, is_48, .var = &cfg.issue2,
      .help = "A few early games read their keys only on an issue 2." },
    { "ULA timing", SI_RADIO, 0, 1, late_opts, has_ula, .var = &cfg.late,
      .help = "Late: a T-state on, as a warm machine may be. Some demos show it." },
};
static const si_item_t picture[] = {
#if !VIDEO_ROWS        /* one mode, and no lines of its own */
    { "Display", SI_RADIO, 0, DISPLAYS - 1, display_opts, .opt_ok = display_ok, .var = &cfg.display,
#if FRANK_VIDEO_OUT_VGA
      .help = "Every monitor takes 640x480 at 60 Hz. The two at 50 Hz are smooth, and 720x576 has the whole border, but few monitors take them." },
#else
      .help = "720x576 has the whole border. 640x480 cuts it; at 60 Hz it is not smooth, for displays that take nothing else." },
#endif
#endif
    { "Gigascreen", SI_RADIO, 0, 2, giga_opts, .var = &cfg.giga,
      .help = "Two pictures in turn are shown as one, without flicker. By itself: when a program changes them in every frame." },
#if !VIDEO_ROWS
    { "Tube", SI_RADIO, 0, TUBE_PAL, tube_opts, .var = &cfg.tube,
      .help = "Scanlines: every second line is darker. PAL: and colours run a little to the right, as an aerial socket gave them." },
#endif
    { "Colours", SI_RADIO, 0, COLOURS - 1, colour_opts, .var = &cfg.colours, .help = "Black and white is how many of us had it." },
};
static const si_item_t sound[] = {
    { "Output", SI_RADIO, 0, FRANK_AUDIO_HAT, audio_opts, NULL, audio_ok, .get = get_audio, .set = set_audio,
      .help = "Board: its DAC, a HAT or PWM. HDMI: in the cable; if the picture is gone then, hold DEL at power-on." },
    { "Volume", SI_INT, 0, 16, .var = &cfg.volume, .help = "Everything the board plays. 16 is full." },
    { "AY stereo", SI_RADIO, 0, 2, stereo_opts, .var = &cfg.stereo,
      .help = "The channels from left to right: ACB in the east, ABC in the west. A plain 128 is mono." },
    { "TurboSound", SI_RADIO, 0, 2, turbo_opts, .var = &cfg.turbosound, .help = "A second AY beside the first; with FM, both are YM2203." },
};
static const si_item_t extras[] = {
    { "Covox, SounDrive", SI_RADIO, 0, 2, dac_opts, .var = &cfg.dac, .help = "DACs at #FB, #DD on a Scorpion, and at #0F, #1F, #4F, #5F." },
    { "SAA1099", SI_BOOL, .var = &cfg.saa, .help = "The SAM Coupe's sound chip, as a ZXM-SoundCard has it: ports #00FF and #01FF." },
    { "General Sound", SI_RADIO, 0, 2, gs_opts, .opt_ok = gs_ok, .var = &cfg.gs,
      .help = "A card with its own Z80 and four channels. It needs gs105b.rom on the card, in /spectrum." },
    { "Kempston mouse", SI_BOOL, .var = &cfg.mouse, .help = "A USB or PS/2 mouse is one." },
    { "ULAplus", SI_BOOL, .var = &cfg.plus, .help = "64 colours out of 256, for the programs that know it. No Sinclair had it." },
    { "ZX Printer", SI_BOOL, .var = &cfg.printer, .help = "LPRINT and COPY; the menu saves the printout as a picture. It is not there with a Covox at the same port." },
    { "At the back", SI_RADIO, 0, CARTS - 1, cart_opts, .opt_ok = cart_ok, .var = &cfg.cart,
      .help = "Resets. ROMs in /spectrum: esxmmc.bin and esxdos.img, a card's image; mf1, mf128, mf3.rom; if1.rom." },
};
/* ---- the network's ---- */
static const uint8_t *paused(void);
static const char *const net_opts[] = { "Off", "Wire", "Wi-Fi" };
static char pin_names[CARD_PINS][20] FRANK_PSRAM_BSS;
static const char *pin_opts[CARD_PINS];
static bool net_ok(int v) { return v != NET_WIRE || wire_there(); }
static bool by_wifi(void) { return cfg.net == NET_WIFI; }
static bool has_pins(void) { return card_on() && cfg.card != 1; }
static bool has_servers(void) { return card_on() && servers_name(-1, NULL, 0); }
static bool has_clock(void) { return card_on() && cfg.net_clock; }
static const char *zones[ZONES];
static char zone_names[ZONES][12] FRANK_PSRAM_BSS;
static const char *found_text(int i)
{
    static char t[64];
    const netcard_found_t *f;
    if (netcard_scanned(&f) <= i) return "";
    snprintf(t, sizeof t, "%s\t%s%d dBm", f[i].name, f[i].open ? "open, " : "", f[i].dbm);
    return t;
}
static void over_picture(bool on)           /* a card, from the settings' page */
{
    if (on) card_open(paused());
    else card_close();
}
static void ask_password(void)
{
    static char sub[64];
    snprintf(sub, sizeof sub, "of %s", wifi_name);
    if (card_line("PASSWORD", sub, wifi_password, sizeof wifi_password)) wifi_save();
}
static void look_for_networks(void)
{
    card_t c = { .title = "WI-FI", .sub = "Looking for networks...", .text = found_text };
    const netcard_found_t *f;
    int n, r;
    over_picture(true);
    card_look(true);
    card_show(&c);
    while ((n = netcard_scanned(&f)) == -1 && !(ui_input(NULL) & (UI_BTN_B | UI_BTN_MENU | UI_BTN_START))) ui_hal_wait_vblank();
    c.n = n > 0 ? n : 0;
    c.sub = n == -2 ? "The card does not answer: are these its pins?" : n ? "The strongest first" : "There is none here";
    if (n != -1 && (r = card_run(&c, 0)) >= 0) {
        const bool open = f[r].open, same = !strcmp(wifi_name, f[r].name);
        snprintf(wifi_name, sizeof wifi_name, "%s", f[r].name);
        if (open) wifi_password[0] = 0;
        else if (!same) { wifi_password[0] = 0; ask_password(); }
        wifi_save();
    }
    card_look(false);
    over_picture(false);
}
static const char *name_text(void) { return wifi_name[0] ? wifi_name : "None"; }
static const char *password_text(void) { return wifi_password[0] ? "********" : "None"; }
static const char *server_text(void) { return cfg.net_server[0] ? cfg.net_server : "None"; }
static const char *room_text(void) { return cfg.net_room; }
static void set_name(void) { over_picture(true); if (card_line("NETWORK", "Its name, also of one that hides", wifi_name, sizeof wifi_name)) wifi_save(); over_picture(false); }
static void set_password(void) { over_picture(true); ask_password(); over_picture(false); }
static void no_spaces(char *s) { char *to = s; for (; *s; s++) if (*s != ' ' && *s != ',') *to++ = *s; *to = 0; }
static void set_server(void) { over_picture(true); if (card_line("RELAY", "name or address, :port if it is not 1982", cfg.net_server, sizeof cfg.net_server)) no_spaces(cfg.net_server); over_picture(false); }
static void set_room(void)
{
    over_picture(true);
    if (card_line("ROOM", "the same on both machines", cfg.net_room, sizeof cfg.net_room)) no_spaces(cfg.net_room);
    if (!cfg.net_room[0]) snprintf(cfg.net_room, sizeof cfg.net_room, "spectrum");
    over_picture(false);
}
/* an address with a name, a user and a password in it: asked for one after the other */
static void encoded(char *to, size_t n, const char *s)
{
    size_t k = 0;
    for (; *s && k + 4 < n; s++) k += (size_t)snprintf(to + k, n - k, strchr("%@:/ ", *s) ? "%%%02X" : "%c", *s);
    to[k] = 0;
}
static void add_server(void)
{
    static char url[128] FRANK_PSRAM_BSS, user[48] FRANK_PSRAM_BSS, password[64] FRANK_PSRAM_BSS, name[40] FRANK_PSRAM_BSS, all[512] FRANK_PSRAM_BSS;
    char *at;
    snprintf(url, sizeof url, "ftp://");
    user[0] = password[0] = name[0] = 0;
    over_picture(true);
    if (card_line("A SERVER", "ftp:// or sftp://, its address, and a folder", url, sizeof url) && (at = strstr(url, "://")) && at[3]
        && card_line("USER", "nothing: anonymous", user, sizeof user) && (!user[0] || card_line("PASSWORD", "kept in /spectrum/servers.txt", password, sizeof password))) {
        const int head = (int)(at + 3 - url);
        size_t k;
        snprintf(name, sizeof name, "%.*s", (int)strcspn(at + 3, "/:"), at + 3);
        if (card_line("ITS NAME", "as the browser shows it", name, sizeof name) && name[0]) {
            k = (size_t)snprintf(all, sizeof all, "%.*s", head, url);
            if (user[0]) {
                encoded(all + k, sizeof all - k, user);
                k += strlen(all + k);
                all[k++] = ':';
                encoded(all + k, sizeof all - k - 1, password);
                k += strlen(all + k);
                all[k++] = '@';
            }
            snprintf(all + k, sizeof all - k, "%s", at + 3);
            for (char *p = name; *p; p++) if (*p == '/' || *p == ':') *p = '-';
            servers_add(name, all);
        }
        memset(all, 0, sizeof all);
    }
    memset(password, 0, sizeof password);
    over_picture(false);
}
static const char *server_item(int i) { static char t[64]; servers_name(i, t, sizeof t); return t; }
static void forget_server(void)
{
    card_t c = { .title = "FORGET", .sub = "The server, its user and password", .text = server_item };
    int r;
    c.n = servers_name(-1, NULL, 0);
    over_picture(true);
    if ((r = card_run(&c, 0)) >= 0) servers_forget(server_item(r));
    over_picture(false);
}
static const si_item_t network[] = {
    { "Netcard", SI_BOOL, .var = &cfg.wifi, .help = "A FRANK Netcard: Wi-Fi for ZiFi, for the Internet in the file browser, the clock and ZX Net." },
    { "ZX Net", SI_RADIO, 0, NETS - 1, net_opts, .opt_ok = net_ok, .var = &cfg.net,
      .help = "Two machines, an Interface 1 in each. Wire: the console's TX to the other's RX, both ways, and GND. Wi-Fi: a FRANK Netcard." },
    { "Relay", SI_ACTION, .visible = by_wifi, .run = set_server, .screen = true, .text = server_text,
      .help = "The computer that runs tools/zxnet-relay.py: at home, or on the internet." },
    { "Room", SI_ACTION, .visible = by_wifi, .run = set_room, .screen = true, .text = room_text, .help = "Two machines in the same room of a relay are connected." },
    { "Netcard's pins", SI_RADIO, 0, CARD_PINS - 1, pin_opts, card_on, card_pins_ok, .var = &cfg.card,
      .help = "TX to the card's RX, and RX to its TX: any two with a UART that the board does not use." },
    { "They are", SI_INFO, .visible = has_pins, .text = card_pins_text, .help = "Which UART it is, and what else has these pins." },
    { "Look for networks", SI_ACTION, .visible = has_pins, .run = look_for_networks, .screen = true, .help = "Choose one of those that the card hears." },
    { "Network", SI_ACTION, .visible = card_on, .run = set_name, .screen = true, .text = name_text, .help = "Its name. It is kept in /spectrum/wifi.txt." },
    { "Password", SI_ACTION, .visible = card_on, .run = set_password, .screen = true, .text = password_text,
      .help = "It is kept in /spectrum/wifi.txt, as it is: who has the card can read it." },
    { "State", SI_INFO, .visible = card_on, .text = card_text, .help = "A wrong password is tried again every 15 seconds." },
    { "ZiFi", SI_BOOL, .visible = has_pins, .var = &cfg.zifi,
      .help = "A network card for the Spectrum's own programs: ZiFi, a 16550 or a ZX-Uno's UART. With an Interface 1, only the last." },
    { "Add a server", SI_ACTION, .visible = card_on, .run = add_server, .screen = true, .help = "Your own FTP or SFTP server; it is in the browser's Internet then. They are kept in /spectrum/servers.txt." },
    { "Forget a server", SI_ACTION, .visible = has_servers, .run = forget_server, .screen = true, .help = "It goes out of /spectrum/servers.txt." },
    { "Internet clock", SI_BOOL, .visible = card_on, .var = &cfg.net_clock, .help = "The time, for files' dates and for programs; the board's clock chip, if it has one, is set by it." },
    { "Time zone", SI_RADIO, 0, ZONES - 1, zones, has_clock, .var = &cfg.zone, .help = "In summer, one hour more." },
    { "Time", SI_INFO, .visible = card_on, .text = clock_text, .help = "Where it is from: the internet, or the board's clock chip." },
};
static const si_item_t controls[] = {
    { "Run ahead", SI_BOOL, .var = &cfg.ahead,
      .help = "The next frame is shown already, and taken back: a key is seen 20 ms sooner. Not with a tape, or more than 128 KB." },
    { "Joystick", SI_RADIO, 0, JOY_KINDS - 1, joy_opts, .var = &cfg.joystick,
      .help = "The first pad. Sinclair 1 is keys 6 to 0, Sinclair 2 keys 1 to 5. A second pad is the other Sinclair." },
#define PAD_ITEM(label, which, when, text) { label, SI_RADIO, 0, KEY_NAMES - 1, key_names, when, .var = &cfg.pad[which], .help = text }
    PAD_ITEM("Up", PAD_UP, own_keys, "The key that the pad's Up is."), PAD_ITEM("Down", PAD_DOWN, own_keys, "The key that the pad's Down is."),
    PAD_ITEM("Left", PAD_LEFT, own_keys, "The key that the pad's Left is."), PAD_ITEM("Right", PAD_RIGHT, own_keys, "The key that the pad's Right is."),
    PAD_ITEM("Fire", PAD_FIRE, own_keys, "The key that the pad's A and B are."),
    PAD_ITEM("Button X", PAD_X, NULL, "A key for the pad's X. SELECT, pressed alone, shows a whole keyboard."),
    PAD_ITEM("Button Y", PAD_Y, NULL, "A key for the pad's Y."),
    PAD_ITEM("Button L", PAD_L, NULL, "A key for the left shoulder; with SELECT held it loads the quick state."),
    PAD_ITEM("Button R", PAD_R, NULL, "A key for the right shoulder; with SELECT held it saves the quick state."),
    PAD_ITEM("Start", PAD_START, NULL, "A key for START; with SELECT it is this menu."),
    { "Arrow keys", SI_BOOL, .var = &cfg.arrows, .help = "On: they are that joystick, right CTRL its fire. Off: the Spectrum's cursor keys." },
};
static const si_item_t media[] = {
    { "Fast tapes", SI_BOOL, .var = &cfg.fast_tape, .help = "Tapes load as fast as the board can. Off: as long as they took, with their sound." },
    { "Real recorder", SI_BOOL, .visible = cassette_there, .var = &cfg.cassette,
      .help = "LOAD from the board's tape input, as long as no tape from the card plays." },
    { "Save disks", SI_BOOL, .var = &cfg.save_disks,
      .help = "Writes go into the file on the card; for an SCL or FDI, into a TRD made beside it. Off: they are lost." },
    { "Going back", SI_BOOL, .var = &cfg.go_back, .help = "F7 goes back two seconds, and again, up to 48; the debugger goes back step by step. Not with more than 128 KB." },
    { "Drive A", SI_INFO, .text = drive_a, .help = "The browser's Insert puts disks here; Disks, in the menu, takes them out." },
    { "Drive B", SI_INFO, .text = drive_b, .help = "A +3 finds a second drive as soon as there is a disk in it." },
    { "Drive C", SI_INFO, .visible = four_drives, .text = drive_c, .help = "Of the Beta Disk interface." },
    { "Drive D", SI_INFO, .visible = four_drives, .text = drive_d, .help = "Of the Beta Disk interface." },
};
static const si_item_t system_items[] = {
    { "Welcome screen", SI_BOOL, .var = &cfg.welcome, .help = "The Spectrum and its recorder, when the board starts." },
    { "Start at boot", SI_BOOL, .visible = has_last, .get = get_autostart, .set = set_autostart,
      .help = "What was opened last starts by itself; a key on the welcome screen stops that." },
    { "Starts at boot", SI_INFO, .visible = has_autostart, .text = autostart_text, .help = "Another file is the one that starts by itself." },
    { "Forget it", SI_ACTION, .visible = has_autostart, .run = no_autostart, .help = "No file starts by itself any more." },
    { "Restart the board", SI_ACTION, .run = restart, .help = "The settings are saved first." },
    { "Clocks", SI_INFO, .text = clocks_text, .help = "The processor, the PSRAM and the flash, as they run." },
    { "Version", SI_INFO, .text = version_text, .help = "FRANK Spectrum, for the FRANK boards. rh1.tech" },
};
static const si_cat_t cats[] = {
    { "Machine", machine, COUNT(machine), NULL }, { "Picture", picture, COUNT(picture), NULL }, { "Sound", sound, COUNT(sound), NULL },
    { "Extras", extras, COUNT(extras), NULL },
    { "Controls", controls, COUNT(controls), NULL }, { "Media", media, COUNT(media), NULL }, { "Network", network, COUNT(network), NULL },
    { "System", system_items, COUNT(system_items), NULL } };

static void settings(void)
{
    static const settings_ui_ctx_t ctx = { .board = BOARD_ID, .version = FW_VERSION, .cats = cats, .ncats = COUNT(cats) };
    for (int i = 0; i < ZX_MODELS; i++) {
        models[i] = zx_models[i].name;
        there[i] = model_there(i);
    }
    gs_can = gs_there();
    for (int i = 0; i < CARTS; i++) cart_can[i] = cart_there(i);
    for (int i = 0; i < CARD_PINS; i++) {
        if (i < 2) snprintf(pin_names[i], sizeof pin_names[i], "%s", i ? "None" : "The board's");
        else snprintf(pin_names[i], sizeof pin_names[i], "GPIO %d, %d", i * 2 - 4, i * 2 - 3);
        pin_opts[i] = pin_names[i];
    }
    for (int i = 0; i < ZONES; i++) { snprintf(zone_names[i], sizeof zone_names[i], "%s", zone_text(i)); zones[i] = zone_names[i]; }
    settings_ui_run(&ctx);
}

/* ---- the screen ---- */

static bool screen_on(void)
{
    if (!lend_out()) return false;
    pix_font = rom_48 + 0x3D00;
    ui_init();
    ui_hal_reset_keys();
    return true;
}

static void screen_off(void)
{
    lend_in();
    keys_forget();
}

bool menus_welcome(void)
{
    welcome_ctx_t c = { .board = BOARD_ID, .version = FW_VERSION, .clocks = clocks_text(), .machine = zx.model->name };
    bool cut;
    if (!screen_on()) return false;
    cut = welcome_run(&c);
    screen_off();
    return cut;
}

/* what is on the display, the middle 320 x 240 of it, a colour a byte */
static const uint8_t *paused(void)
{
    static uint8_t *shot;
    uint8_t near[64];
    for (int i = 0; i < 64; i++) near[i] = (uint8_t)zx_plus_near(i);
    const uint8_t *const fb = lend_aside(shown);
    if (!shot && !(shot = frank_psram_malloc(SHOT_W * SHOT_H))) return NULL;
    for (int y = 0; y < SHOT_H; y++) for (int x = 0; x < SHOT_W; x++) {
        const int c = shown_mixed() ? zx_mixed_pixel(fb, x + (ZX_W - SHOT_W) / 2, y + (ZX_H - SHOT_H) / 2) : zx_pixel(fb, (x + (ZX_W - SHOT_W) / 2) * 2, y + (ZX_H - SHOT_H) / 2);
        shot[y * SHOT_W + x] = (uint8_t)(c < 16 ? c : near[c - 16]);
    }
    return shot;
}

/* ---- the menu: what is chosen is done when the machine is back ---- */

enum { NOTHING, LOAD, MOUNT, SAVE_STATE, LOAD_STATE, PLAY, REWIND, SEEK, TAPE_OUT, NEW_TAPE, SAVED_TAPE, NEW_TRD, NEW_DSK, DISKS_OUT, CHEATS, POKE,
       KEYBOARD, RESET, TRDOS, NEW_MDR, BUTTON, DEBUGGER, PRINTOUT, STOP_RZX, RECORD, STOP_REC };
static struct { int act, a, b; } todo;
static int do_it(int act, int a, int b) { todo.act = act; todo.a = a; todo.b = b; return CARD_QUIT; }

static struct { const char *text; int what; } items[20];
static int nitems;
static void item(const char *text, int what) { items[nitems].text = text; items[nitems++].what = what; }
static const char *item_text(int i) { return items[i].text; }
/* one of items[]; its `what`, or CARD_* */
static int pick(const char *title, const char *sub, int *sel, const char *esc)
{
    const card_t c = { .title = title, .sub = sub, .n = nitems, .text = item_text, .esc = esc };
    const int r = card_run(&c, *sel);
    if (r < 0) return r;
    *sel = r;
    return items[r].what;
}

static bool there_is[STATES + 1];
static const char *state_text(int i)
{
    static char t[32];
    if (!i) snprintf(t, sizeof t, "Quick state\t%s", there_is[0] ? "F8 loads it" : "empty");
    else snprintf(t, sizeof t, "State %d\t%s", i, there_is[i] ? "saved" : "empty");
    return t;
}
static const uint8_t *state_behind(int i) { return there_is[i] ? state_shot(i) : NULL; }
static int states_menu(bool save)
{
    const card_t c = { .title = save ? "SAVE" : "LOAD", .sub = save ? "The machine as it is now. A saved state is written over." : "The machine as it was then",
                       .n = STATES + 1, .text = state_text, .shot = state_behind };
    int r;
    for (int i = 0; i <= STATES; i++) there_is[i] = state_there(i);
    r = save ? 1 : 0;
    while (r < STATES && there_is[r] == save) r++;      /* the first empty one, or the first that is there */
    r = card_run(&c, there_is[r] == save ? save : r);
    if (r < 0) return r;
    if (!save && !there_is[r]) return CARD_BACK;
    return do_it(save ? SAVE_STATE : LOAD_STATE, r, 0);
}

static const char *block_text(int i)
{
    static char t[72];
    snprintf(t, sizeof t, "%d  %s", i + 1, machine_tape_block(i));
    return t;
}
static int tape_menu(void)
{
    static char sub[96] FRANK_PSRAM_BSS, to[64] FRANK_PSRAM_BSS;
    int sel = 0;
    for (;;) {
        int r;
        nitems = 0;
        if (machine_tape()) {
            item(tape_playing() ? "Stop\tF9" : "Play\tF9", PLAY);
            item("Rewind", REWIND);
            item("Its blocks", SEEK);
            item("Take it out", TAPE_OUT);
        }
        snprintf(to, sizeof to, "SAVE to a new tape\tnow %.32s", record_name());
        item(to, NEW_TAPE);
        item("Put the saved tape in", SAVED_TAPE);
        snprintf(sub, sizeof sub, "%s", machine_tape() ? machine_tape_name() : "No tape is in: they are in Files");
        r = pick("TAPE", sub, &sel, NULL);
        if (r < 0) return r;
        if (r != SEEK) return do_it(r, 0, 0);
        {
            const card_t c = { .title = "BLOCKS", .sub = sub, .n = machine_tape_blocks(), .text = block_text };
            r = card_run(&c, tape_at());
            if (r >= 0) return do_it(SEEK, r, 0);
            if (r != CARD_BACK) return r;
        }
    }
}

static int disks_menu(void)
{
    static char lines[4][80] FRANK_PSRAM_BSS, fresh[2][48] FRANK_PSRAM_BSS;
    const int drive = zx.model->fdc ? cfg.drive & 1 : cfg.drive;
    int sel = 0, r;
    for (;;) {
        nitems = 0;
        for (int i = 0; i < (zx.model->fdc ? 2 : 4); i++) {
            snprintf(lines[i], sizeof lines[i], machine_has_if1() ? "Microdrive %c%s\t%s" : "Drive %c%s\t%s", (machine_has_if1() ? '1' : 'A') + i, i == drive ? " *" : "", drive_text(i));
            item(lines[i], 100 + i);
        }
        snprintf(fresh[0], sizeof fresh[0], "New TR-DOS disk in %c", 'A' + cfg.drive);
        snprintf(fresh[1], sizeof fresh[1], "New +3 disk in %c", 'A' + (cfg.drive & 1));
        if (machine_has_if1()) item("New cartridge in *", NEW_MDR);
        else if (!zx.model->fdc) item(fresh[0], NEW_TRD);
        else item(fresh[1], NEW_DSK);
        if (machine_disks()) item("Take all disks out", DISKS_OUT);
        r = pick("DISKS", "* is where Insert and a new disk go", &sel, NULL);
        if (r < 0) return r;
        if (r < 100) return do_it(r, r == NEW_DSK ? cfg.drive & 1 : cfg.drive, 0);
        cfg.drive = r - 100;
        return disks_menu();
    }
}

static bool wanted[POK_CHEATS];
static const char *cheat_text(int i)
{
    static char t[64];
    if (i == cheats.cheats) return "POKE a byte";
    snprintf(t, sizeof t, "%s\t%s", cheats.cheat[i].name, wanted[i] ? "On" : "Off");
    return t;
}
static int cheats_menu(void)
{
    const card_t c = { .title = "CHEATS", .sub = cheats.cheats ? "They work when the menu closes" : "None for this program: NAME.pok beside it has them",
                       .n = cheats.cheats + 1, .text = cheat_text };
    int sel = 0;
    bool changed = false;
    for (int i = 0; i < cheats.cheats; i++) wanted[i] = cheats.cheat[i].on;
    for (;;) {
        const int r = card_run(&c, sel);
        if (r < 0) {
            if (changed) todo.act = CHEATS;
            return r;
        }
        sel = r;
        if (r == cheats.cheats) {
            static char sub[32];
            const int a = card_number("ADDRESS", "16384 to 65535", 32768, 65535), b = a < 0 ? a : (snprintf(sub, sizeof sub, "into %d", a), card_number("VALUE", sub, 0, 255));
            if (b == CARD_QUIT) return b;
            if (b >= 0) return do_it(POKE, a, b);
        } else {
            const int k = cheats.cheat[r].asks;
            wanted[r] = !wanted[r];
            if (wanted[r] && k >= 0) {
                const int v = card_number("VALUE", cheats.cheat[r].name, cheats.poke[k].value, 255);
                if (v < 0) wanted[r] = false;
                else cheats.poke[k].value = (uint8_t)v;
            }
            changed = true;
        }
    }
}

static int main_menu(const char *title)
{
    enum { FILES = 200, SAVE, LOADS, TAPE, DISKS, CHEAT, SETTINGS };
    static char sub[160] FRANK_PSRAM_BSS;
    static int sel;
    int r;
    int printed;
    printer_paper(&printed);
    if (rzx_active()) snprintf(sub, sizeof sub, "A recording plays: %u:%02u of %u:%02u", rzx_at() / 3000, rzx_at() / 50 % 60, rzx_frames() / 3000, rzx_frames() / 50 % 60);
    else if (rec_active()) snprintf(sub, sizeof sub, "Recording: %u:%02u", rec_frames() / 3000, rec_frames() / 50 % 60);
    else snprintf(sub, sizeof sub, title[0] ? "%s  \xC2\xB7  %s" : "%s", zx.model->name, title);
    sel = 0;
    for (;;) {
        nitems = 0;
        item("Resume", 199);
        if (rzx_active()) item("Stop the recording, and play on", STOP_RZX);
        else if (rec_active()) item("Stop recording", STOP_REC);
        item("Files\tF11", FILES);
        item("Save state\tF5", SAVE);
        item("Load state\tF8", LOADS);
        item("Tape", TAPE);
        item("Disks", DISKS);
        item("Cheats", CHEAT);
        item("Keyboard on the screen", KEYBOARD);
        if (zx_button()) item(zx.shadow == SHADOW_MULTIFACE ? "Multiface button\tF6" : "Magic button\tF6", BUTTON);
        if (printed) item("Save the printout", PRINTOUT);
        if (!rzx_active() && !rec_active() && rec_can()) item("Record from here", RECORD);
        item("Debugger\tF4", DEBUGGER);
        item("Reset", RESET);
        if (machine_has_trdos()) item("Reset to TR-DOS", TRDOS);
        item("Settings", SETTINGS);
        r = pick("PAUSED", sub, &sel, "resume");
        switch (r) {
        case FILES: return CARD_FILES;
        case SAVE: case LOADS: r = states_menu(r == SAVE); break;
        case TAPE: r = tape_menu(); break;
        case DISKS: r = disks_menu(); break;
        case CHEAT: r = cheats_menu(); break;
        case SETTINGS:
            card_close();
            settings();
            card_open(paused());
            r = CARD_BACK;
            break;
        case KEYBOARD: case RESET: case TRDOS: case BUTTON: case DEBUGGER: case PRINTOUT: case STOP_RZX: case RECORD: case STOP_REC: return do_it(r, 0, 0);
        default: return r == CARD_FILES ? r : CARD_QUIT;
        }
        if (r != CARD_BACK) return r;
    }
}

/* what changed goes to work */
static void apply(const config_t *before)
{
    if (cfg.display != before->display) video_display(cfg.display);
    video_colours(cfg.colours);
    sound_set(cfg.stereo, cfg.turbosound);
    if (cfg.audio != before->audio) frank_audio_switch((frank_audio_out_t)cfg.audio, 44100);
    zx.issue2 = cfg.issue2;
    if (cfg.dac != before->dac || cfg.saa != before->saa || cfg.gs != before->gs || cfg.mouse != before->mouse || cfg.plus != before->plus || cfg.printer != before->printer
        || cfg.zifi != before->zifi || cfg.wifi != before->wifi || cfg.net != before->net || cfg.card != before->card) plug_extras();
    history_keep(cfg.go_back);
    if (memcmp(before, &cfg, sizeof cfg)) history_hole();
    if (cfg.model != before->model || cfg.cart != before->cart) {
        if (!start_model(cfg.model)) cfg.model = before->model;
    } else if (cfg.late != before->late) zx_set_late(cfg.late || zx.model->late);
}

static const char *net_why_not(void) { return talk_why; }
static const browser_net_t internet = { remote_list, remote_get, net_why_not, netcard_fast };

void menus_run(bool files)
{
    static config_t before FRANK_PSRAM_BSS;
    static char path[256] FRANK_PSRAM_BSS, title[96] FRANK_PSRAM_BSS;
    const char *const slash = strrchr(last_file, '/');
    bool from_menu = false;
    char *dot;

    disks_save();
    before = cfg;
    todo.act = NOTHING;
    snprintf(title, sizeof title, "%s", slash ? slash + 1 : last_file);
    if ((dot = strrchr(title, '.')) && dot != title) *dot = 0;
    if (!screen_on()) return;
    for (;;) {
        if (files) {
            const browser_ctx_t c = { .board = BOARD_ID, .version = FW_VERSION, .dir = cfg.dir, .dir_size = sizeof cfg.dir, .last = last_file,
                                      .where = file_where, .drive = &cfg.drive, .net = online_there() ? &internet : NULL };
            talk_wait = browser_wait;
            remote_progress = browser_progress;
            const browser_result_t r = browser_run(&c, path, sizeof path);
            if (r == BROWSER_LOAD || r == BROWSER_MOUNT) { do_it(r == BROWSER_LOAD ? LOAD : MOUNT, 0, 0); break; }
            if (r == BROWSER_BACK && !from_menu) break;
            files = false;
        } else {
            const uint8_t *const shot = paused();
            int r;
            if (!shot) break;
            card_open(shot);
            from_menu = true;
            r = main_menu(title);
            card_close();
            if (r != CARD_FILES) break;
            files = true;
        }
    }
    screen_off();

    apply(&before);
    switch (todo.act) {
    case LOAD: if (!open_file(path, true)) overlay_say("That file cannot be used"); break;
    case MOUNT:
        if (zxinfo_is_disk(zxinfo_kind(path))) insert_disk(cfg.drive, path);
        else open_file(path, false);
        break;
    case SAVE_STATE: state_save(todo.a); break;
    case LOAD_STATE: state_load(todo.a); break;
    case PLAY: tape_play(!tape_playing()); break;
    case REWIND: tape_rewind(); break;
    case SEEK: tape_seek(todo.a); break;
    case TAPE_OUT: tape_out(); break;
    case NEW_TAPE: record_new(); break;
    case SAVED_TAPE: record_insert(); break;
    case NEW_TRD: disk_new(false, todo.a); break;
    case NEW_DSK: disk_new(true, todo.a); break;
    case DISKS_OUT: disks_out(); break;
    case CHEATS: for (int i = 0; i < cheats.cheats; i++) pok_set(&cheats, i, wanted[i]); history_hole(); break;
    case POKE: zx_poke((uint16_t)todo.a, (uint8_t)todo.b); history_hole(); break;
    case KEYBOARD: overlay_keyboard_show(true); break;
    case RESET: if (cfg.model == before.model) machine_reset(); break;
    case BUTTON: machine_button(); break;
    case DEBUGGER: debugger_run(true); break;
    case PRINTOUT: printout_save(); break;
    case STOP_RZX: rzx_close(); break;
    case RECORD: rec_begin(); break;
    case STOP_REC: rec_stop(); break;
    case NEW_MDR: mdr_new(todo.a); break;
    case TRDOS: machine_boot_trdos(); break;
    default: break;
    }
    if (memcmp(&cfg, &before, sizeof cfg)) config_save();
}

static void cmd_set(const char *a)
{
    static config_t before FRANK_PSRAM_BSS;
    char key[24], value[64];
    if (away()) return;
    if (sscanf(a, "%23s %63s", key, value) == 2) {
        before = cfg;
        config_set(key, value);
        apply(&before);
        config_save();
    } else snprintf(key, sizeof key, "%s", a);
    config_print(key);
}

void menus_commands(void) { frank_console_add("set", cmd_set, "[KEY [VALUE]]: a setting, as settings.ini has it; none: all of them"); }
