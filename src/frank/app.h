/*
 * frank-spectrum: what the board's files share
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef FRANK_APP_H
#define FRANK_APP_H

#include <stdbool.h>
#include <stdint.h>
#include "ff.h"
#include "pok.h"
#include "zx.h"

/* ---- the settings (config.c): /spectrum/settings.ini ---- */
enum { JOY_KEMPSTON, JOY_SINCLAIR1, JOY_SINCLAIR2, JOY_CURSOR, JOY_QAOP, JOY_KEYS, JOY_KINDS };
enum { PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_FIRE, PAD_X, PAD_Y, PAD_L, PAD_R, PAD_START, PAD_KEYS };
enum { DISPLAY_576, DISPLAY_480_50, DISPLAY_480_60, DISPLAYS };
enum { NET_OFF, NET_WIRE, NET_WIFI, NETS };
enum { CARD_PINS = 26, ZONE_UTC = 24, ZONES = 53 };
extern const char *const card_pins[CARD_PINS];
enum { COLOURS_NORMAL, COLOURS_BRIGHT, COLOURS_GREY, COLOURS };
typedef struct {
    int model, issue2, late;
    int display, colours;
    int display_other;                      /* the one of the output that this build has not */
    int audio, volume, stereo, turbosound;  /* frank_audio_out_t; 0 to 16; SOUND_* */
    int joystick, arrows;                   /* the arrow keys are one too */
    int pad[PAD_KEYS];                      /* key_names[]: the first five for JOY_KEYS */
    int fast_tape, save_disks;
    int dac, saa, mouse, gs, plus, printer; /* what is plugged in; dac: DAC_*; gs: 1 512 KB, 2 2 MB; plus: ULAplus */
    int cart;                               /* CART_*: what is at the back and has a ROM */
    int giga;                               /* GIGA_* */
    int go_back;                            /* keep the last minute */
    int ahead;                              /* show the next frame already */
    int tube;                               /* TUBE_* */
    int net, cassette;                      /* NET_*; a real recorder */
    int card;                               /* the Netcard's pins: esp.c */
    int wifi, zifi, net_clock, zone;        /* the Netcard is on; what for; half hours, ZONE_UTC is 0 */
    char net_server[64], net_room[17];      /* the relay, HOST or HOST:PORT; who is in the same room is connected */
    int welcome;
    int drive;                              /* where the browser's "insert only" goes */
    char dir[192];                          /* the browser's */
    char autostart[256];
} config_t;
extern config_t cfg;
void config_load(void);
void config_set(const char *key, const char *value);
void config_print(const char *key);         /* "": all */
bool config_save(void);

/* ---- the picture and the sound (main.c) ---- */
extern uint8_t buffers[2][ZX_FB];
extern uint8_t *volatile shown;             /* the one on the display */
void video_unmix(uint8_t *fb);              /* one of buffers[]: no Gigascreen in it any more */
bool shown_mixed(void);                     /* it is of two pictures: zx_mixed_pixel() */
enum { SHOW_PICTURE, SHOW_BLACK, SHOW_MENUS };
bool video_show(int what);                  /* false: this output has no room for the menus */
/* composite and the PIO's HDMI (VIDEO_PIO) take rows of 320 bytes through a palette, 240 of them, and have one
 * mode; the PIO's menus are 640 x 480 */
#if FRANK_VIDEO_OUT_CVBS || FRANK_VIDEO_OUT_COMPOSITE || VIDEO_PIO
#define VIDEO_ROWS 1
#else
#define VIDEO_ROWS 0
#endif
void video_menu_palette(const uint32_t *rgb);   /* VIDEO_ROWS: the menus' colours, 256 */
void video_display(int display);            /* DISPLAY_* */
void video_colours(int colours);
uint32_t video_colour(int i);               /* 0xRRGGBB, as it is shown */
void sound_hold(bool on);                   /* on: core 1 is out of sound.c when it returns */

/* ---- the machine, its files and disks (machine.c) ---- */
extern uint8_t machine_rom[32768], machine_trdos[16384];
extern int machine_model;                   /* which one it is; zx.model is a copy */
bool start_model(int model);                /* false: no ROM on the card, or no memory */
bool model_there(int model);                /* its ROM is */
bool machine_has_trdos(void);
void machine_boot_trdos(void);
enum { DAC_OFF, DAC_CLONES, DAC_ON };
enum { CART_NONE, CART_DIVMMC, CART_MULTIFACE, CART_IF1, CARTS };
enum { GIGA_OFF, GIGA_AUTO, GIGA_ON };
enum { TUBE_OFF, TUBE_LINES, TUBE_PAL };
void plug_extras(void);                     /* as cfg says; CART_* only when a model starts */
bool gs_there(void);                        /* its files are on the card */
bool cart_there(int cart);
void extras_tick(void);
void machine_reset(void);                   /* with a cartridge that is in */
void machine_button(void);                  /* the "magic" one: F6 */
bool machine_has_if1(void);
void mdr_new(int drive);                    /* a cartridge for FORMAT */
void tape_out(void);
void disks_out(void);                       /* all of them, saved first */
bool machine_tape(void);                    /* one is in */
const char *machine_tape_name(void);
int machine_tape_blocks(void);              /* the list: tapefile.h */
const char *machine_tape_block(int i);
bool machine_disks(void);
extern char last_file[256];                 /* opened last; "" none */
bool open_file(const char *path, bool run); /* false: refused, and why is on the console */
bool insert_disk(int drive, const char *path);
const char *file_where(const char *path);   /* "In drive A", or NULL */
const char *drive_text(int drive);          /* the name of what is in it */
void disks_tick(void);                      /* every frame: saves what has been written to */
void disks_save(void);                      /* now */
void machine_commands(void);
/* files: whole ones, in PSRAM (free() them); and back, under another name until all of it is there */
uint8_t *file_load(const char *name, UINT *size);
bool file_put(const void *data, size_t n);  /* inside of write() */
bool file_whole(const char *path, bool (*write)(int), int arg);
void file_new_name(char *path, size_t room, const char *end);   /* one that there is not yet */
bool disk_blank_file(const char *path, int drive);  /* a +3's */

/* ---- states and more (states.c) ---- */
enum { STATES = 8 };                        /* 1 to 8; 0 is the quick one */
bool state_there(int slot);
bool state_save(int slot);
bool state_load(int slot);
const uint8_t *state_shot(int slot);        /* its picture for ingame.h */
void back_step(void);
void rec_begin(void);                       /* a recording (rzxrec.h) into a new file */
void rec_tick(void);                        /* every frame */
void record_tick(void);                     /* every frame: what the ROM SAVEs */
void record_new(void);
void record_insert(void);
const char *record_name(void);
void disk_new(bool three, int drive);
void picture_save(void);
void printout_save(void);                   /* what is on the ZX Printer's paper, and then new paper */
extern pok_t cheats;
bool cheats_open(const char *path);
void cheats_find(const char *program);
void states_commands(void);

/* ---- over the picture (overlay.c) ---- */
void overlay_say(const char *format, ...) __attribute__((format(printf, 1, 2)));
void overlay_draw(uint8_t *fb);             /* into the finished frame */
bool overlay_keyboard(void);
void overlay_keyboard_show(bool on);
enum { OVER_UP = 1, OVER_DOWN = 2, OVER_LEFT = 4, OVER_RIGHT = 8, OVER_PRESS = 16, OVER_CAPS = 32, OVER_SYMBOL = 64 };
int overlay_keyboard_pad(unsigned held, unsigned pressed, uint8_t keys[3]);

/* a whole page of 40 x 28 */
void overlay_page(uint8_t *fb, char rows[28][41], int bright);
void overlay_text(uint8_t *fb, int x, int y, const char *s, int colour);   /* on black */

/* ---- the debugger (debugger.c) ---- */
void debugger_run(bool from_picture);       /* until it says go; true: between two frames */
void debugger_commands(void);

/* ---- keys and joysticks (keys.c) ---- */
enum { WANT_MENU = 1, WANT_FILES = 2, WANT_SAVE = 4, WANT_LOAD = 8, WANT_BACK = 16, WANT_PICTURE = 32, WANT_BUTTON = 64, WANT_DEBUGGER = 128 };
enum { KEY_NAMES = 41 };
extern const char *const key_names[KEY_NAMES];  /* what a pad's button can be; 0: nothing */
bool keys_fast(void);                       /* F10 is down: do not wait for the display */
unsigned keys_poll(void);                   /* into zx.keys and zx.kempston; WANT_* */
void keys_type(const char *text, bool then_play);   /* and then the tape starts */
bool keys_menu_event(uint8_t *hid, bool *down);     /* while the menus are shown */
void keys_forget(void);
void keys_commands(void);

/* ---- the machine's memory lent to the menus (lend.c) ---- */
bool lend_out(void);                        /* the machine does not exist until lend_in() */
void lend_in(void);
bool lend_is_out(void);                     /* a console command that needs it says "in the menus" */
const uint8_t *lend_aside(const void *p);   /* where p's bytes are meanwhile */
uint8_t *lend_row(int y);
bool away(void);                            /* lend_is_out(), and says so on the console */

/* ---- wires (wire.c) ---- */
void wires_init(void);                      /* the console comes in by interrupts from here on */
void wires_tick(void);                      /* before every frame */
bool wire_there(void);                      /* there is a UART for ZX Net */
bool cassette_there(void);                  /* this board has a tape input */

/* ---- the Netcard (esp.c) ---- */
extern char wifi_name[33], wifi_password[65];   /* /spectrum/wifi.txt */
void wifi_load(void);
bool wifi_save(void);
void card_init(void (*line)(const char *));
void card_tick(void);                       /* before every frame, and in the menus */
void card_look(bool on);                    /* for networks: netcard_scanned() */
bool card_pins_ok(int v);                   /* a value of cfg.card that this board can have */
const char *card_pins_text(void);
const char *card_text(void);
bool card_on(void);
uint32_t card_bad(void);                    /* bytes that did not come as they were */

/* ---- what it is good for (online.c) ---- */
void online_init(void);
void online_tick(uint32_t ms);
bool online_there(void);                    /* the browser may have an Internet */
const char *zone_text(int v);
const char *clock_text(void);
void servers_load(void);                    /* /spectrum/servers.txt */
int servers_name(int i, char *name, size_t n);      /* how many there are; the name of number i */
bool servers_add(const char *name, const char *url);
bool servers_forget(const char *name);

/* ---- the menus (menus.c) ---- */
bool menus_welcome(void);                   /* true: a button cut it short */
void menus_run(bool files);
void menus_commands(void);

#endif
