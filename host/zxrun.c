/*
 * frank-spectrum: the machine without a board or a window, for the tests
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * zxrun MODEL ROM COMMAND...
 *   run N            N frames
 *   snap FILE        a snapshot, SNA or Z80
 *   szx FILE         save the machine
 *   divmmc ROM IMAGE a divMMC with that card (written to), then a reset
 *   if1 ROM MDR      an Interface 1 and a cartridge in drive 1; - is a new one. mdr FILE saves it
 *   mf ROM           a Multiface
 *   nmi              the button on one of them
 *   printer          a ZX Printer; paper FILE: what is on it, as a PBM
 *   ulaplus          that is there
 *   gs ROM, gs2 ROM  a General Sound with 512 KB, with 2 MB
 *   sound            TurboSound FM, SAA1099, SounDrive and Covox
 *   rom FILE         an Interface 2's cartridge
 *   break ADDRESS    step, over, out, go: the debugger, and what it shows when it stops
 *   rzx FILE         play that recording to its end
 *   dump FILE        the 6912 bytes of the screen
 *   tape FILE        insert a TAP, TZX, PZX or CSW, play it
 *   save FILE        what the ROM saves from here on goes to the end of this TAP
 *   fast             from here on load it as fast as it goes
 *   trdos FILE       a Beta Disk interface with this ROM
 *   disk FILE        into drive A; - is one never formatted
 *   boot             reset, into TR-DOS
 *   ay FILE          plays that; SONG N: another of its songs, from 0
 *   wav FILE N       N frames of sound into a file
 *   type TEXT        keys, one after the other: letters and digits as on the keyboard,
 *                    ^x with SYMBOL SHIFT, _x with CAPS SHIFT, ` is both shifts, ~ is ENTER
 *   until TEXT N     until the screen shows it, N frames at most: or it is a failure;
 *                    "scroll?" is answered on the way, and what scrolls off is printed
 *   text             print the screen as text
 *   shot FILE        the picture as a PPM
 *   selftest         the board's ~C selftest~
 *   late             the ULA is warm
 *   card TTY NAME PASSWORD RELAY[:PORT] ROOM MS   the same by a FRANK Netcard; cardscan, cardtext; zifi, zifitext
 *   net IN OUT MS    an Interface 1's network: lines from and to these two (mkfifo); a frame takes MS milliseconds
 *   issue2           a 48K's older ULA
 *   dsk FILE         into a +3's drive A; - is a blank one, for +3DOS
 *   dck FILE         a cartridge into a TC2068
 *   regs             where the program is, and the paging
 *   peek ADDR        that byte, as a machine code program sees it
 *   time             the CPU's speed so far
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "aytune.h"
#include "cartridge.h"
#include "disk.h"
#include "debug.h"
#include "gs.h"
#include "microdrive.h"
#include "plus3disk.h"
#include "printer.h"
#include "rzx.h"
#include "snapshot.h"
#include "szx.h"
#include "tape.h"
#include "zx.h"
#include "zxnet.h"
#include "netcard.h"
#include "relay.h"
#include "zifi.h"
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

static bool fast;
static FILE *saved;
static bool save(const uint8_t *data, size_t n) { return fwrite(data, 1, n, saved) == n && !fflush(saved); }
static FILE *net_out;
static int net_in = -1, net_ms;
static bool wire_send(const char *line) { return fprintf(net_out, "~C net %s~\n", line) > 0 && !fflush(net_out); }
static void net_frame(void)
{
    static char s[1100];
    static size_t n;
    char c;
    usleep((useconds_t)net_ms * 1000);
    while (read(net_in, &c, 1) == 1) {
        if (c != '~' && n < sizeof s - 1) { s[n++] = c; continue; }
        s[n] = 0;
        n = 0;
        if (!strncmp(s, "C net ", 6)) zxnet_line(zx.frames, s + 6);
    }
    zxnet_tick(zx.frames, wire_send);
}
/* a Netcard at a tty, or tools/netcard-emu's of frank-react */
static int card_at = -1;
static void card_write(const void *p, size_t n) { if (write(card_at, p, n) != (ssize_t)n) printf("the card takes nothing\n"); }
static void card_line(const char *s) { zxnet_line(zx.frames, s); }
static void card_frame(void)
{
    uint8_t b[256];
    struct timespec t;
    ssize_t n;
    usleep((useconds_t)net_ms * 1000);
    clock_gettime(CLOCK_MONOTONIC, &t);
    while ((n = read(card_at, b, sizeof b)) > 0) netcard_bytes(b, (size_t)n);
    netcard_tick((uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000));
    relay_tick((uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000), card_line);
    zxnet_tick(zx.frames, relay_send);
    zifi_tick((uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000), "FrankEmu", NULL);
}
static void frame(void) { zx_frame(); if (net_out) net_frame(); if (card_at >= 0) card_frame(); if (aytune_active()) aytune_frame(); if (saved) tape_save_frame(fast, save); if (fast) tape_fast_frame(); }

static FILE *state;
static bool keep(const void *p, size_t n) { return fwrite(p, 1, n, state) == n; }

static FILE *card;
static bool card_get(uint32_t n, uint8_t *p) { return !fseek(card, (long)n * 512, SEEK_SET) && fread(p, 1, 512, card) == 512; }
static bool card_set(uint32_t n, const uint8_t *p) { return !fseek(card, (long)n * 512, SEEK_SET) && fwrite(p, 1, 512, card) == 512 && !fflush(card); }

static uint8_t *load(const char *name, size_t *size)
{
    FILE *f = fopen(name, "rb");
    uint8_t *p;
    if (!f) { printf("FAIL: no %s\n", name); exit(1); }
    fseek(f, 0, SEEK_END);
    *size = (size_t)ftell(f);
    rewind(f);
    p = malloc(*size + 1);
    if (fread(p, 1, *size, f) != *size) exit(1);
    fclose(f);
    return p;
}

/* a cell of the screen by the ROM's character set, inverted ones too */
static char cell(int y, int x)
{
    const uint8_t *const font = zx.rom + zx.model->basic * 16384 + 0x3D00;
    uint8_t c[8];
    for (int i = 0; i < 8; i++) c[i] = zx.screen[(y & 0x18) << 8 | i << 8 | (y & 7) << 5 | x];
    for (int inverse = 0; inverse < 2; inverse++) {
        for (int n = 0; n < 96; n++) if (!memcmp(c, font + n * 8, 8)) return (char)(n == 95 ? '(' : 32 + n);
        for (int i = 0; i < 8; i++) c[i] ^= 0xFF;
    }
    return '?';
}

static const char *text(void)
{
    static char s[24 * 33 + 1];
    char *p = s;
    for (int y = 0; y < 24; y++) {
        for (int x = 0; x < 32; x++) *p++ = cell(y, x);
        while (p > s && p[-1] == ' ') p--;
        *p++ = '\n';
    }
    *p = 0;
    return s;
}

static void key(int code, bool down)
{
    if (down) zx.keys[code >> 4] &= (uint8_t)~(1 << (code & 15));
    else zx.keys[code >> 4] |= (uint8_t)(1 << (code & 15));
}

static void type(const char *s)
{
    static const char rows[8][6] = { "\1zxcv", "asdfg", "qwert", "12345", "09876", "poiuy", "~lkjh", " \2mnb" };
    int shift = -1;
    for (; *s; s++) {
        if (*s == '^') { shift = 0x71; continue; }
        if (*s == '_') { shift = 0x00; continue; }
        if (*s == '`') {
            key(0x00, true); key(0x71, true);
            for (int f = 0; f < 5; f++) frame();
            key(0x00, false); key(0x71, false);
            for (int f = 0; f < 7; f++) frame();
            continue;
        }
        for (int i = 0; i < 40; i++) if (rows[i / 5][i % 5] == *s) {
            const int code = i / 5 << 4 | i % 5;
            if (shift >= 0) key(shift, true);
            key(code, true);
            for (int f = 0; f < 5; f++) frame();
            key(code, false);
            if (shift >= 0) key(shift, false);
            for (int f = 0; f < 7; f++) frame();
        }
        shift = -1;
    }
}

static void shot(const char *name)
{
    /* 704 across if a line has some of a Timex's 512 */
    const uint32_t *const hires = (const uint32_t *)(const void *)(zx.fb + ZX_PICTURE);
    FILE *f = fopen(name, "wb");
    int wide = 1;
    for (int i = 0; i < ZX_H * 2; i++) if (hires[i]) wide = 2;
    fprintf(f, "P6 %d %d 255\n", ZX_W * wide, ZX_H);
    for (int y = 0; y < ZX_H; y++) for (int x = 0; x < ZX_W * wide; x++) {
        const int c = zx_pixel(zx.fb, x * (3 - wide), y), v = c & 8 ? 0xFF : 0xCD;
        if (c < 16) { fputc(c & 2 ? v : 0, f); fputc(c & 4 ? v : 0, f); fputc(c & 1 ? v : 0, f); }
        else for (int k = 8; k >= 0; k -= 4) fputc((zx.plus_rgb[c - 16] >> k & 15) * 17, f);
    }
    fclose(f);
}

static void wav(const char *name, int frames)
{
    static int16_t pcm[1100 * 2];
    uint32_t h[11] = { 0x46464952, 0, 0x45564157, 0x20746D66, 16, 0x20001, 44100, 176400, 0x100004, 0x61746164, 0 };
    FILE *f = fopen(name, "wb");
    while (sound_render(pcm)) { }
    fwrite(h, 4, 11, f);
    while (frames-- > 0) {
        int n;
        frame();
        while ((n = sound_render(pcm))) h[10] += (uint32_t)fwrite(pcm, 4, (size_t)n, f) * 4;
    }
    h[1] = h[10] + 36;
    rewind(f);
    fwrite(h, 4, 11, f);
    fclose(f);
}

int main(int argc, char **argv)
{
    static uint8_t fb[ZX_FB] __attribute__((aligned(4)));
    const clock_t start = clock();
    size_t size;
    int model = -1;

    if (argc < 3) return 2;
    for (int i = 0; i < ZX_MODELS; i++) if (!strcmp(zx_models[i].id, argv[1])) model = i;
    if (model < 0) { printf("FAIL: no model %s\n", argv[1]); return 2; }
    zx.fb = fb;
    {
        const uint8_t *const rom = load(argv[2], &size);
        static uint8_t more[56 * 16384];
        const bool prof = size == 256 * 1024 && zx_models[model].paging == PAGING_SCORPION;
        if (size != zx_models[model].rom_k * 1024u && !prof) { printf("FAIL: the ROM's size\n"); return 2; }
        zx_more = more;
        zx_init(model, rom);
        zx.profrom = prof;
        zx_map();
    }
    for (int i = 3; i < argc; i++) {
        const char *const c = argv[i];
        if (!strcmp(c, "run")) for (int n = atoi(argv[++i]); n > 0; n--) frame();
        else if (!strcmp(c, "fast")) fast = true;
        else if (!strcmp(c, "tape")) { const uint8_t *p = load(argv[++i], &size); if (!tape_insert(p, size)) { printf("FAIL: the tape\n"); return 1; } tape_play(true); }
        else if (!strcmp(c, "save")) saved = fopen(argv[++i], "ab");
        else if (!strcmp(c, "trdos")) zx_trdos(load(argv[++i], &size));
        else if (!strcmp(c, "boot")) zx_trdos_boot();
        else if (!strcmp(c, "disk")) {
            const char *const name = argv[++i];
            const uint8_t *const p = *name == '-' ? NULL : load(name, &size);
            if (!(p ? disk_insert(0, name, p, size) : disk_blank(0))) { printf("FAIL: the disk %s\n", name); return 1; }
        } else if (!strcmp(c, "ay")) {
            static uint8_t low[32768];
            const uint8_t *const font = zx.rom + zx.model->basic * 16384 + 0x3D00, *const p = load(argv[++i], &size);
            if (!aytune_open(p, size, low, font)) { printf("FAIL: the tune\n"); return 1; }
        } else if (!strcmp(c, "song")) aytune_song(atoi(argv[++i]));
        else if (!strcmp(c, "wav")) wav(argv[i + 1], atoi(argv[i + 2])), i += 2;
        else if (!strcmp(c, "snap")) {
            const char *const name = argv[++i];
            const uint8_t *p = load(name, &size);
            if (snapshot_model(name, p, size) != model || !snapshot_load(name, p, size)) {
                printf("FAIL: the snapshot %s, model %d\n", name, snapshot_model(name, p, size));
                return 1;
            }
            free((void *)p);
        } else if (!strcmp(c, "divmmc")) {
            const uint8_t *const rom = load(argv[++i], &size);
            card = fopen(argv[++i], "r+b");
            if (size != 8192 || !card) { printf("FAIL: the divMMC\n"); return 1; }
            fseek(card, 0, SEEK_END);
            divmmc_plug(rom, (uint32_t)(ftell(card) / 512), card_get, card_set);
            zx_reset();
        } else if (!strcmp(c, "if1")) {
            const uint8_t *const rom = load(argv[++i], &size), *p = NULL;
            if (strcmp(argv[++i], "-")) p = load(argv[i], &size);
            if (!if1_plug(rom) || !mdr_insert(0, p, size)) { printf("FAIL: the Interface 1\n"); return 1; }
        } else if (!strcmp(c, "mdr")) {
            FILE *f = fopen(argv[++i], "wb");
            const uint8_t *const p = mdr_data(0, &size);
            fwrite(p, 1, size, f);
            fclose(f);
        } else if (!strcmp(c, "mf")) {
            if (!multiface_plug(load(argv[++i], &size))) return 1;
        } else if (!strcmp(c, "gs") || !strcmp(c, "gs2")) {
            static uint8_t ram[2048 * 1024];
            if (!gs_plug(load(argv[++i], &size), ram, c[2] ? sizeof ram : 512 * 1024)) return 1;
            zx.extras |= EXTRA_GS;
            extra_reset();
        } else if (!strcmp(c, "sound")) { sound_set(SOUND_ACB, TS_FM); zx.extras |= EXTRA_DAC | EXTRA_SAA; }
        else if (!strcmp(c, "printer")) zx.extras |= EXTRA_PRINTER;
        else if (!strcmp(c, "ulaplus")) zx.extras |= EXTRA_ULAPLUS;
        else if (!strcmp(c, "paper")) {
            int lines;
            const uint8_t *const p = printer_paper(&lines);
            FILE *f = fopen(argv[++i], "wb");
            fprintf(f, "P4 256 %d\n", lines);
            fwrite(p, 32, (size_t)lines, f);
            fclose(f);
            printf("%d lines printed\n", lines);
        } else if (!strcmp(c, "rom")) {
            const uint8_t *const p = load(argv[++i], &size);
            if (size != 16384) return 1;
            zx.if2 = p;
            zx_reset();
        } else if (!strcmp(c, "break")) debug_toggle((uint16_t)strtol(argv[++i], NULL, 0));
        else if (!strcmp(c, "step") || !strcmp(c, "over") || !strcmp(c, "out") || !strcmp(c, "go")) {
            static char rows[DEBUG_ROWS][DEBUG_COLUMNS + 1];
            int frames = 0;
            debug_go(*c == 's' ? DEBUG_STEP : *c == 'g' ? DEBUG_GO : c[1] == 'v' ? DEBUG_OVER : DEBUG_OUT);
            while (debug_frame()) if (++frames == 2000) { printf("FAIL: it does not stop\n"); return 1; }
            debug_text(rows, zx.cpu.hl.w);
            for (int k = 0; k < DEBUG_ROWS; k++) if (rows[k][0]) printf("%s\n", rows[k]);
        } else if (!strcmp(c, "nmi")) {
            zx_nmi();
        } else if (!strcmp(c, "rzx")) {
            const char *const name = argv[++i];
            uint8_t *const p = load(name, &size);
            const uint8_t *snap;
            char inside[64];
            int state;
            if (!rzx_open(p, size)) { printf("FAIL: %s is no recording\n", name); return 1; }
            state = rzx_snapshot(inside, &snap, &size);
            if (state != RZX_INSIDE || snapshot_model(inside, snap, size) != model || !snapshot_load(inside, snap, size) || !rzx_start()) {
                printf("FAIL: %s: %d %s, model %d\n", name, state, inside, state == RZX_INSIDE ? snapshot_model(inside, snap, size) : -1);
                return 1;
            }
            while ((state = rzx_frame()) == RZX_PLAYS) { }
            printf("%s: %s, %u of %u frames, %s\n", state == RZX_END ? "PASS" : "FAIL", name, rzx_at(), rzx_frames(), rzx_creator());
            if (state != RZX_END) return 1;
        } else if (!strcmp(c, "szx")) {
            state = fopen(argv[++i], "wb");
            if (!szx_save(model, keep) || fclose(state)) { printf("FAIL: saving\n"); return 1; }
        } else if (!strcmp(c, "dump")) {
            FILE *f = fopen(argv[++i], "wb");
            fwrite(zx.screen, 1, 6912, f);
            fclose(f);
        }
        else if (!strcmp(c, "type")) type(argv[++i]);
        else if (!strcmp(c, "text")) fputs(text(), stdout);
        else if (!strcmp(c, "shot")) shot(argv[++i]);
        else if (!strcmp(c, "selftest")) {
            uint32_t hash = 2166136261u;
            zx_init(model, zx.rom);
            for (int f = 0; f < 300; f++) {
                memset(zx.keys, 0x1F, sizeof zx.keys);
                if (f >= 200 && f < 206) zx.keys[6] &= (uint8_t)~1;
                frame();
                for (unsigned j = 0; j < ZX_PICTURE; j++) hash = (hash ^ fb[j]) * 16777619u;
                if (f % 100 != 99) continue;
                for (unsigned j = 0; j < sizeof zx_ram; j++) hash = (hash ^ ((const uint8_t *)zx_ram)[j]) * 16777619u;
                printf("selftest %s %d %08x pc %04x t %d\n", zx.model->id, f + 1, (unsigned)hash, zx.cpu.pc.w, zx.t);
            }
        }
        else if (!strcmp(c, "net")) {
            /* both ends open at once, whoever comes first */
            net_in = open(argv[i + 1], O_RDWR | O_NONBLOCK);
            net_out = fopen(argv[i + 2], "r+");
            net_ms = atoi(argv[i + 3]);
            i += 3;
            if (net_in < 0 || !net_out) { printf("FAIL: the net\n"); return 1; }
            tcflush(net_in, TCIOFLUSH);
        } else if (!strcmp(c, "card")) {
            netcard_config_t w = { 0 };
            card_at = open(argv[i + 1], O_RDWR | O_NONBLOCK | O_NOCTTY);
            if (card_at < 0) { printf("FAIL: the card\n"); return 1; }
            snprintf(w.name, sizeof w.name, "%s", argv[i + 2]);
            snprintf(w.password, sizeof w.password, "%s", argv[i + 3]);
            net_ms = atoi(argv[i + 6]);
            i += 6;
            netcard_start(&w, card_write, NULL);
            relay_set(strcmp(argv[i - 2], "-") ? argv[i - 2] : NULL, argv[i - 1]);
        } else if (!strcmp(c, "cardtext")) {
            const netcard_found_t *f;
            const int n = netcard_scanned(&f);
            printf("card: %s; %s; %d networks", netcard_text(), relay_text(), n);
            for (int j = 0; j < n; j++) printf(", %s %d", f[j].name, f[j].dbm);
            printf("\n");
        } else if (!strcmp(c, "cardscan")) netcard_scan();
        else if (!strcmp(c, "zifi")) { if (zifi_open()) zx.extras |= EXTRA_ZIFI; }
        else if (!strcmp(c, "zifitext")) printf("zifi: %s\n", zifi_text());
        else if (!strcmp(c, "nettext")) { char s[160]; zxnet_text(s, sizeof s, zx.frames); printf("net: %s\n", s); }
        else if (!strcmp(c, "late")) zx_set_late(true);
        else if (!strcmp(c, "issue2")) zx.issue2 = true;
        else if (!strcmp(c, "regs")) printf("PC %04X SP %04X I %02X, #7FFD %02X, #1FFD %02X, %s\n", zx.cpu.pc.w, zx.cpu.sp.w, zx.cpu.i, zx.p7ffd, zx.p1ffd, zx.dos ? "TR-DOS" : "");
        else if (!strcmp(c, "peek")) { const uint16_t a = (uint16_t)strtoul(argv[++i], NULL, 0); printf("%04X: %02X\n", a, zx_peek(a)); }
        else if (!strcmp(c, "dsk")) {
            const char *const name = argv[++i];
            const uint8_t *const p = *name == '-' ? NULL : load(name, &size);
            if (!(p ? plus3_insert(0, p, size) : plus3_blank(0))) { printf("FAIL: the disk %s\n", name); return 1; }
        } else if (!strcmp(c, "dck")) {
            uint8_t *const p = load(argv[++i], &size);
            if (!cartridge_insert(p, size)) { printf("FAIL: the cartridge\n"); return 1; }
        }
        else if (!strcmp(c, "time")) {
            const double s = (double)(clock() - start) / CLOCKS_PER_SEC;
            printf("%u frames in %.2f s: %.0f a second\n", zx.frames, s, zx.frames / s);
        } else if (!strcmp(c, "until")) {
            const char *const what = argv[++i];
            int n = atoi(argv[++i]);
            while (n > 0 && !strstr(text(), what)) {
                if (strstr(text(), "scroll?")) {
                    fputs(text(), stdout);
                    type("a");
                }
                for (int j = 0; j < 10; j++) frame();
                n -= 10;
            }
            if (n <= 0) { printf("FAIL: no \"%s\" on the screen:\n%s", what, text()); return 1; }
        } else { printf("FAIL: what is %s?\n", c); return 2; }
    }
    return 0;
}
