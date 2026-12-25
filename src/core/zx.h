/*
 * frank-spectrum: the machine. Pure C, the same on the board and on the desktop.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Time is in T-states of the CPU from the start of the frame, which is where INT
 * goes low (T-state 0 is the first with INT low). There is one machine, `zx`.
 */
#ifndef FRANK_ZX_H
#define FRANK_ZX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "z80_core.h"

/* what runs all the time is in SRAM on the board, not behind the flash's cache */
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define ZX_FAST __attribute__((section(".time_critical.zx"), noinline))
#else
#define ZX_FAST
#endif

#define ZX_W 352            /* the picture, two pixels a byte, the left one in the high nibble */
#define ZX_H 288
#define ZX_STRIDE (ZX_W / 2)
#define ZX_PICTURE (ZX_STRIDE * ZX_H)
/* a buffer is the picture and then, for each line, 64 bits: unit n (8 pixels, 4 bytes) of it
 * is one of a Timex's in 512 across: two bytes of 16 pixels, then ink and paper as nibbles, then 0;
 * or, if its last byte is 1, ULAplus's: 8 pixels, nothing, the attribute as it is */
#define ZX_FB (ZX_PICTURE + ZX_H * 8)
#define ZX_BORDER_X 48
#define ZX_BORDER_Y 48

enum { ZX_48, ZX_128, ZX_PLUS2, ZX_PLUS2A, ZX_PLUS3, ZX_PENTAGON, ZX_PENTAGON512, ZX_PENTAGON1024,
       ZX_SCORPION, ZX_SCORPIONTP, ZX_TC2048, ZX_TC2068, ZX_MODELS };

/* how it pages and decodes its ports */
enum { PAGING_48, PAGING_128, PAGING_512, PAGING_1024, PAGING_SCORPION, PAGING_PLUS3, PAGING_TIMEX };

/* what a model is: everything that differs is here, not in the code's branches */
typedef struct {
    const char *id, *name;
    uint32_t cpu_hz, ay_hz;
    uint16_t line_t, lines;         /* T-states a line, lines a frame */
    uint16_t int_t;                 /* how long INT is low */
    /* the ULA's, "early" timing; a late one is all of these a T-state on */
    uint16_t fetch_t;               /* the first bitmap byte is on the bus */
    uint16_t paper_t;               /* what the border is there is what shows where the paper begins */
    uint8_t  border_step;           /* T-states between two looks at the border colour: 4 or 1 */
    uint16_t contend_t;             /* the first T-state held up; 0: never */
    uint8_t  contend_n;             /* held up in this many of a line's T-states */
    uint8_t  pattern[8];            /* by how much, from contend_t */
    bool     single;                /* a cell is read every 4 T-states; else two and two in 8 */
    uint8_t  banks;                 /* bit n: RAM bank n is contended */
    bool     io_contended;          /* so are ports, and T-states without MREQ */
    bool     floating_bus;
    bool     late;                  /* the ULA is a late one: so were all the +2s anyone has measured */
    bool     snow;                  /* the refresh can spoil the ULA's reads */
    uint8_t  paging;                /* PAGING_* */
    bool     paged;                 /* #7FFD and an AY */
    bool     fdc;                   /* a +3's disk controller */
    bool     even_m1;               /* an opcode fetch from RAM begins on an even T-state */
    bool     turbo_waits;           /* at 7 MHz RAM is shared with the video, and INT drops it to 3.5 */
    uint8_t  ram_banks;             /* of 16 KB; those from 8 on are at zx_more */
    uint16_t rom_k;                 /* KB of ROM */
    uint8_t  basic;                 /* which 16 KB of them are the 48K's BASIC, and its letters */
} zx_model_t;

extern const zx_model_t zx_models[ZX_MODELS];

typedef struct {
    z80_t cpu;
    const zx_model_t *model;
    int      end;                   /* where in the frame the CPU's budget ends */
    int      t;                     /* between runs: where in the frame the machine is */
    uint8_t  turbo;                 /* 1: the CPU has two clocks in a T-state of the frame */
    uint8_t  part;                  /* and is this many of them past t */
    bool     fast;                  /* what the program wants turbo to be */
    uint32_t frame_t;
    uint32_t frames;
    uint8_t  late;                  /* 1: the ULA is warm */
    bool     issue2;

    /* the memory map */
    uint8_t *rd[8], *wr[8];         /* by 8 KB; wr NULL: ROM */
    uint8_t  contended[8];          /* 0, 1: by the ULA's pattern, 2: Scorpion's turbo */
    uint16_t watch[8];              /* the ULA reads this many bytes from the slot's start */
    uint8_t *screen;                /* the bank the ULA shows */
    uint8_t  p7ffd, p1ffd, eff7;
    uint8_t  dec, hsr;              /* Timex: ports #FF and #F4 */
    uint8_t *dock[8];               /* a Timex cartridge, by 8 KB; NULL: nothing there */
    uint8_t  dock_ram;              /* bit n: that one can be written to */
    uint8_t  mode;                  /* the ULA's: the SCLD's bits 0 to 2, or MODE_16 */
    uint8_t *screen2;               /* MODE_16: the other bank */
    bool     locked;
    bool     basic_in;              /* the 48K's BASIC is at 0 */
    uint8_t  plane;                 /* of a Scorpion's ProfROM (256 KB) */
    bool     profrom;
    uint8_t  bus;                   /* +2A/+3: the last byte to or from contended memory */
    int      bus_t;                 /* and when */
    const uint8_t *rom;
    const uint8_t *if2;             /* an Interface 2's cartridge, 16 KB, in the ROM's place; NULL: none */
    bool     low_ram;               /* the first ROM is RAM: for AY files */

    /* the Beta Disk interface: there if it has a ROM (16 KB). In at a fetch from #3Dxx of
     * the 48K's ROM, and its ports with it; out again at one from RAM */
    const uint8_t *trdos;
    bool     dos;

    /* the refresh spoiling the ULA's reads: I points at contended memory */
    bool     snowing;
    uint8_t  snow, snow_r;          /* SNOW_*, for one pair of cells: */
    int      snow_y, snow_x;
    const uint8_t *snow_bank;

    /* the ULA */
    uint8_t  fe;                    /* the last OUT to it */
    uint8_t  keys[8];               /* half rows, a bit 0 where a key is down */
    uint8_t  kempston;
    uint8_t  delay[256];            /* by the T-state in the line */
    int      line, unit;            /* what is drawn next */
    int      unit_t;                /* and when the ULA does it */
    int      bitmap;                /* fetched and waiting for its attribute, or -1 */
    uint8_t  flash;                 /* 0 or 0xFF */
    uint8_t *fb;                    /* ZX_STRIDE * ZX_H */

    /* plugged in at the back (extras.c): they stay over a reset */
    uint32_t extras;                /* EXTRA_* */
    int      io_t;                  /* when: for those that extra_in() and extra_out() ask */
    uint8_t  shadow;                /* SHADOW_*: what has a ROM of its own over the machine's */
    bool     plus_on;               /* ULAplus: its 64 colours are used, and those: as written (GRB 332), as 12 bits of RGB */
    uint8_t  plus_reg, plus[64];
    uint16_t plus_rgb[64];
    uint8_t  mouse_x, mouse_y, mouse_buttons;       /* y upwards; bit 0 right, 1 left, 2 middle */

    /* a recording plays (zx_frame_replay): what every IN gives */
    bool     replay, replay_over;   /* over: it asked for more than there is */
    const uint8_t *replay_in;
    unsigned replay_n;              /* left of them */
    bool     quiet;                 /* it has all been before (media/history.h): nothing goes to a disk or a printer */
    bool     ahead;                 /* it will not have been (ahead.h) */

    /* what a session is made of: every IN's byte, up to log_room of them, and how many opcodes were fetched */
    bool     log;
    uint8_t *log_in;
    unsigned log_n, log_room, fetches;
    unsigned ones;                  /* zx_part_one() since zx_part_begin() */

    /* the search for who did it: writes to spy[0], or fetches from any of them */
    uint8_t  spies;                 /* 0: nobody looks */
    bool     spy_fetch, spied;
    uint16_t spy[8];
    uint8_t *trace;                 /* for the beam's page: a byte for each T-state of the frame, TRACE_*; or NULL */

    /* the tape's side of the EAR input */
    int    (*ear)(int t);           /* NULL: nothing there; else the level at t */
} zx_t;

extern zx_t zx;
extern uint8_t zx_ram[8][16384];
extern uint8_t *zx_more;            /* the banks from 8 on; NULL: 0 to 7 again. Set before zx_init() */
enum { MODE_16 = 8 };               /* Pentagon 1024: 16 colours, a nibble a pixel */

/* rom: model->rom_k KB (256 on a Scorpion is a ProfROM: set zx.profrom after). Resets it too. */
void zx_init(int model, const uint8_t *rom);
void zx_reset(void);
void zx_set_late(bool late);
/* to the end of the frame; zx.fb has the picture then */
void zx_frame(void);
/* a frame of a recording: it ends after that many opcode fetches (what R counts), wherever the beam is. INT comes at
 * its start (not if INT_NONE): INT_PULSE, low for int_t; INT_GATE, taken there if the CPU listens, or not at all;
 * INT_NOW: even right after an EI; INT_OURS: to the T-state as zx_frame() does */
enum { TRACE_NONE, TRACE_HELD, TRACE_SCREEN, TRACE_BORDER, TRACE_SOUND, TRACE_PAGE };   /* what is higher hides the lower */
enum { INT_NONE, INT_PULSE, INT_GATE, INT_NOW, INT_OURS };
void zx_frame_replay(unsigned fetches, int rule, int int_t);
/* zx_frame() taken apart: begin, one until it is done, end */
void zx_part_begin(void);
bool zx_part_done(void);
void zx_part_one(void);
void zx_part_end(void);
void zx_page(uint8_t value);        /* an OUT to #7FFD */
void zx_page2(uint8_t value);       /* an OUT to #1FFD */
void zx_map(void);                  /* the tables, from the state above */
uint8_t *zx_bank(unsigned n);       /* 16 KB of RAM */
uint8_t zx_peek(uint16_t addr);
bool ahead_kept(const uint8_t *at);
void ahead_keep(const uint8_t *at);
void zx_poke(uint16_t addr, uint8_t value);

/* ---- the ULA (ula.c) ---- */
/* what colour a pixel of a picture is, 2 * ZX_W across: 0 to 15, or 16 and up: ULAplus's zx.plus_rgb[] */
int zx_pixel(const uint8_t *fb, int x, int y);
/* Gigascreen: the finished picture fb and the one before it, to be seen together. Where 8 pixels differ, fb gets both
 * instead: its mark, as for a Timex's 512, then two bitmaps, the earlier first, and two pairs of colours (a bit 0's in
 * the low nibble). No more than two colours in 8 pixels, or they stay as they are. was: last is such a picture itself. */
void zx_mix(uint8_t *fb, const uint8_t *last, bool was);
void zx_unmix(uint8_t *fb);         /* only the later picture again */
int zx_mixed_pixel(const uint8_t *fb, int x, int y);    /* zx_pixel() of the later one, x of ZX_W */
int zx_plus_near(int i);            /* of the 16 the one most like that one */
enum { SNOW_NONE, SNOW_R, SNOW_TWICE };
void ula_snow(int t);               /* an opcode fetch begins at t, and its refresh is in the ULA's memory */
void ula_frame_start(void);
void ula_run(int t);                /* do all it does before T-state t */
uint8_t ula_floating(int t);        /* what is on its data bus */
uint8_t ula_gate_array(int t);      /* the +2A's and +3's: it keeps the last byte */
uint8_t ula_attribute(int t);       /* a Scorpion's port #FF: the attribute it has latched */

enum { EXTRA_DAC = 1, EXTRA_SAA = 2, EXTRA_MOUSE = 4, EXTRA_SHADOW = 8, EXTRA_GS = 16, EXTRA_ULAPLUS = 32, EXTRA_PRINTER = 64, EXTRA_ZIFI = 128 };
void extra_reset(void);
void extra_time(int t);             /* the machine has come to there */
/* true: it is theirs */
bool extra_out(uint16_t port, uint8_t value, int t);
bool extra_in(uint16_t port, int t, uint8_t *value);

/* ---- the Beta Disk's controller (fdc.c); its disks are in media/disk.h ---- */
uint8_t fdc_in(int t, uint8_t port);
void fdc_out(int t, uint8_t port, uint8_t value);
void fdc_reset(void);
bool fdc_busy(void);
void *fdc_memory(size_t *size);     /* its state, for a snapshot */
/* rom: NULL takes the interface away. zx_init() does too. */
void zx_trdos(const uint8_t *rom);
void zx_trdos_boot(void);           /* reset, and into TR-DOS: it runs the disk's "boot" */

/* ---- expansions with a ROM over the machine's (shadow.c, divmmc.c); one at a time ----
 * zx_init() takes them out: to be plugged in again after it. */
enum { SHADOW_NONE, SHADOW_DIVMMC, SHADOW_MULTIFACE, SHADOW_IF1 };
/* rom: 8 KB, copied; the card's sectors of 512 bytes. Its RAM stays when it is plugged in again. */
bool divmmc_plug(const uint8_t *rom, uint32_t sectors, bool (*get)(uint32_t, uint8_t *), bool (*set)(uint32_t, const uint8_t *));
bool multiface_plug(const uint8_t *rom);        /* 8 KB that stay: a 48K's One, a 128's 128, a +3's 3 */
bool if1_plug(const uint8_t *rom);              /* 8 KB that stay; its microdrives are in microdrive.h */
void shadow_unplug(void);
void shadow_reset(void);
void shadow_map(void);
void shadow_traps(void **fetch_page);
void shadow_before(uint16_t fetch);
void shadow_after(uint16_t fetch);
void shadow_button(void);
bool shadow_in(uint16_t port, uint8_t *value);
bool shadow_out(uint16_t port, uint8_t value);
/* of the divMMC, for shadow.c */
void divmmc_unplug(void);
void divmmc_reset(void);
void divmmc_map(void);
void divmmc_traps(void **fetch_page);
void divmmc_before(uint16_t fetch);
void divmmc_after(uint16_t fetch);
bool divmmc_in(uint16_t port, uint8_t *value);
bool divmmc_out(uint16_t port, uint8_t value);
/* the button on a divMMC, a Multiface, a Beta Disk, a Scorpion: an NMI */
void zx_nmi(void);
bool zx_button(void);               /* there is one */
bool shadow_in_now(void);           /* its memory is: no moment for a snapshot */

/* ---- a +3's disk controller (media/plus3.cpp) ---- */
uint8_t plus3_status(int t);
uint8_t plus3_in(int t);
void plus3_out(int t, uint8_t value);
void plus3_motor(bool on);
void plus3_reset(void);

/* ---- the sound (sound.c) ----
 * The machine puts what happens into a queue, with its T-state; sound_render()
 * takes it out a frame at a time and may do so on the other core. */
enum { SOUND_MONO, SOUND_ABC, SOUND_ACB };
void sound_reset(void);
void sound_mute(bool on);                   /* on: registers change and nothing is heard; off: the chips are told what they missed */
void sound_aside(bool on);                  /* on: nothing is heard; off: and it was not, the registers are as before */
void sound_fe(int t, uint8_t value);
void sound_dac(int t, int which, uint8_t value);    /* 0 and 1 left, 2 and 3 right */
void sound_saa(int t, bool address, uint8_t value);
void sound_ear(int t, int level);           /* the tape, as one hears it */
void sound_ay_write(int t, uint16_t port, uint8_t value);
uint8_t sound_ay_read(int t);
uint8_t sound_ay_reg(int chip, int reg);
int sound_ay_chip(void);                    /* of the two */
int sound_ay_selected(void);                /* the register, or above 15 */
void sound_frame_end(void);
/* 44100 a second, left and right one after the other. The frame's samples (about
 * 882, never more than 1100), or 0: no whole frame is there. */
int sound_render(int16_t *out);
enum { TS_OFF, TS_ON, TS_FM };
void sound_set(int stereo, int turbosound);
/* the queue's memory, for who wants to lend it while neither side runs; to be put back as it was */
uint8_t *sound_memory(size_t *size);
extern volatile uint32_t sound_rate;        /* 44100, or a little off it to follow the output */
extern uint32_t sound_skipped;              /* frames left out to catch up with the machine */
extern uint32_t sound_lost;                 /* events there was no room for */

#endif
