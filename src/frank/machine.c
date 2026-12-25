/*
 * frank-spectrum: which machine it is, and the files that go into it and come back out
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app.h"
#include "zifi.h"
#include "aytune.h"
#include "cartridge.h"
#include "debug.h"
#include "disk.h"
#include "frank/platform.h"
#include "frank/psram.h"
#include "frank/video.h"
#include "plus3disk.h"
#include "snapshot.h"
#include "rzx.h"
#include "tape.h"
#include "gs.h"
#include "history.h"
#include "microdrive.h"
#include "szx.h"
#include "tapefile.h"
#include "zxinfo.h"

extern const uint8_t rom_48[], rom_128[], rom_plus2[], rom_plus3[];

uint8_t machine_rom[32768] __attribute__((aligned(4)));
uint8_t machine_trdos[16384] __attribute__((aligned(4)));
char last_file[256] FRANK_PSRAM_BSS;
int machine_model;                          /* the one that is there: ZX_* */
static bool has_trdos;                      /* /spectrum/trdos.rom was on the card */
static uint8_t *tape_data;
static size_t tape_size;
static char tape_path[256] FRANK_PSRAM_BSS;

/* ---- the drives: a Beta Disk's four, or a +3's two ---- */

static struct {
    char path[256];                         /* where it is saved: "" nowhere */
    bool failed;                            /* the card would not take it: not again until the next write */
    int  wait;                              /* frames without a write until it is saved */
} beta[DISK_DRIVES] FRANK_PSRAM_BSS, plus3[2] FRANK_PSRAM_BSS;

static void save_mdr(int i);
static bool beta_changed(int i) { return disk[i].track && disk[i].changed; }
static bool plus3_changed(int i) { size_t n; bool c; return plus3_image(i, &n, &c) && c; }

/* ---- saving ------------------------------------------------------------------------------ */

static FIL out FRANK_PSRAM_BSS;
bool file_put(const void *data, size_t n)
{
    UINT done;
    frank_watchdog_feed();
    return f_write(&out, data, (UINT)n, &done) == FR_OK && done == n;
}

/* path with another end, and a number before it if there is such a file already */
void file_new_name(char *path, size_t room, const char *end)
{
    char stem[256];
    FILINFO f;
    char *dot;
    snprintf(stem, sizeof stem, "%s", path);
    if ((dot = strrchr(stem, '.')) && dot > strrchr(stem, '/')) *dot = 0;
    snprintf(path, room, "%.240s%s", stem, end);
    for (int i = 2; i < 100 && f_stat(path, &f) == FR_OK; i++) snprintf(path, room, "%.240s-%d%s", stem, i, end);
}

/* a whole file: under another name first, so that the old one is there until the new one is */
bool file_whole(const char *path, bool (*write)(int), int drive)
{
    char part[260];
    bool ok;
    snprintf(part, sizeof part, "%s~", path);
    if (f_open(&out, part, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    ok = write(drive);
    ok = f_close(&out) == FR_OK && ok;
    if (!ok) { f_unlink(part); return false; }
    f_unlink(path);
    return f_rename(part, path) == FR_OK;
}

static bool write_udi(int i) { return disk_udi(&disk[i], file_put); }
static bool write_plus3(int i) { size_t n; bool c; const uint8_t *const p = plus3_image(i, &n, &c); return file_put(p, n); }
static bool write_trd(int i)
{
    static uint8_t track[4096] FRANK_PSRAM_BSS;
    const int n = disk_trd_tracks(&disk[i]), step = 3 - disk[i].sides;
    for (int t = 0; t < n; t++) {
        if (!disk_trd_track(&disk[i], t * step, track)) memset(track, 0, sizeof track);
        if (!file_put(track, sizeof track)) return false;
    }
    return true;
}

/* the changed tracks, where they are in the file; those that a short file lacks before them */
static bool update_trd(int i)
{
    static uint8_t track[4096] FRANK_PSRAM_BSS;
    const disk_t *const d = &disk[i];
    const int n = disk_trd_tracks(d), step = 3 - d->sides;
    int last = -1;
    bool ok = true;
    if (f_open(&out, beta[i].path, FA_WRITE | FA_OPEN_EXISTING) != FR_OK) return false;
    for (int t = 0; t < n; t++) if (d->dirty[t * step >> 3] >> (t * step & 7) & 1) last = t;
    for (int t = 0; ok && t <= last; t++) {
        const FSIZE_t at = (FSIZE_t)t * 4096;
        if (!(d->dirty[t * step >> 3] >> (t * step & 7) & 1) && f_size(&out) >= at + 4096) continue;
        if (!disk_trd_track(d, t * step, track)) memset(track, 0, sizeof track);
        ok = f_lseek(&out, at) == FR_OK && file_put(track, sizeof track);
    }
    return f_close(&out) == FR_OK && ok;
}

static void save_beta(int i)
{
    const zxf_kind_t k = zxinfo_kind(beta[i].path);
    const bool trd = disk_trd_tracks(&disk[i]) != 0;
    char path[256];
    bool ok;
    if (!beta[i].path[0]) return;
    snprintf(path, sizeof path, "%s", beta[i].path);
    if (k == ZXF_TRD && trd) ok = update_trd(i);
    else if (k == ZXF_UDI) ok = file_whole(path, write_udi, i);
    else {                                  /* an SCL or FDI cannot take it back, and a TRD not everything */
        file_new_name(path, sizeof path, trd ? ".trd" : ".udi");
        ok = file_whole(path, trd ? write_trd : write_udi, i);
        if (ok) snprintf(beta[i].path, sizeof beta[i].path, "%s", path);
    }
    beta[i].failed = !ok;
    if (ok) disk_saved(&disk[i]);
    if (!ok) overlay_say("Disk %c could NOT be saved", 'A' + i);
    printf("disk %c: %s %s\n", 'A' + i, ok ? "saved to" : "COULD NOT BE SAVED to", path);
}

static void save_plus3(int i)
{
    bool ok;
    if (!plus3[i].path[0]) return;
    ok = file_whole(plus3[i].path, write_plus3, i);
    plus3[i].failed = !ok;
    if (ok) plus3_saved(i);
    if (!ok) overlay_say("Disk %c could NOT be saved", 'A' + i);
    printf("disk %c: %s %s\n", 'A' + i, ok ? "saved to" : "COULD NOT BE SAVED to", plus3[i].path);
}

/* one that +3DOS can use, in a file of its own from the start */
bool disk_blank_file(const char *path, int drive)
{
    if (drive < 0 || drive > 1) return false;
    disks_save();
    if (!plus3_blank(drive)) return false;
    snprintf(plus3[drive].path, sizeof plus3[drive].path, "%s", path);
    if (file_whole(path, write_plus3, drive)) { plus3_saved(drive); return true; }
    plus3_eject(drive);
    plus3[drive].path[0] = 0;
    return false;
}

void disks_save(void)
{
    if (!cfg.save_disks) return;
    for (int i = 0; i < DISK_DRIVES; i++) if (beta_changed(i)) save_beta(i);
    for (int i = 0; i < 2; i++) if (plus3_changed(i)) save_plus3(i);
    for (int i = 0; i < 4; i++) save_mdr(i);
}

/* a second and a half after the last byte that was written: programs write in bursts */
void disks_tick(void)
{
    static uint32_t writes;
    const bool more = writes != disk_writes;
    writes = disk_writes;
    if (!cfg.save_disks) return;
    for (int i = 0; i < DISK_DRIVES; i++) {
        if (more) beta[i].wait = 75, beta[i].failed = false;
        else if (beta_changed(i) && !beta[i].failed && beta[i].wait && !--beta[i].wait) save_beta(i);
    }
    for (int i = 0; i < 2; i++) {
        if (more) plus3[i].wait = 75, plus3[i].failed = false;
        else if (plus3_changed(i) && !plus3[i].failed && plus3[i].wait && !--plus3[i].wait) save_plus3(i);
    }
}

/* ---- the machine --------------------------------------------------------------------------- */

static bool load_rom(const char *name, uint8_t *to, UINT size)
{
    FIL f;
    UINT n = 0;
    if (f_open(&f, name, FA_READ) != FR_OK) return false;
    if (f_size(&f) == size) f_read(&f, to, size, &n);
    f_close(&f);
    return n == size;
}

/* the card, or the ROM on it, may come later than the machine */
static void find_trdos(void)
{
    if (!has_trdos) has_trdos = load_rom("/spectrum/trdos.rom", machine_trdos, sizeof machine_trdos);
    if (has_trdos && !zx.trdos && !aytune_active() && zx.shadow != SHADOW_DIVMMC && zx.shadow != SHADOW_IF1 && !zx.if2) zx_trdos(machine_trdos);
}

static const char *rom_name(int model)
{
    return model == ZX_TC2048 ? "/spectrum/tc2048.rom" : model == ZX_TC2068 ? "/spectrum/tc2068.rom"
         : model == ZX_SCORPION || model == ZX_SCORPIONTP ? "/spectrum/scorpion.rom" : NULL;
}

bool model_there(int model)
{
    FILINFO f;
    const char *const name = rom_name(model);
    return !name || f_stat(name, &f) == FR_OK;
}

static bool keep_rzx;
static char if2_name[256] FRANK_PSRAM_BSS;  /* the cartridge that is in */
/* ---- what is plugged in ---- */

static const char esx_rom[] = "/spectrum/esxmmc.bin", esx_card[] = "/spectrum/esxdos.img", gs_rom[] = "/spectrum/gs105b.rom",
    if1_rom[] = "/spectrum/if1.rom";
static FIL card FRANK_PSRAM_BSS;            /* the divMMC's: a file, so that no program can harm the real one */
static bool card_open, card_dirty;
/* an image may be cut off where its file system has nothing yet: that much is zeros, and it grows when it is written to */
static uint32_t card_sectors(void)
{
    uint8_t *const b = frank_psram_malloc(512);
    uint32_t n = (uint32_t)(f_size(&card) / 512), all = 0;
    UINT k;
    if (b && f_lseek(&card, 0) == FR_OK && f_read(&card, b, 512, &k) == FR_OK && k == 512 && b[11] == 0 && b[12] == 2 && b[510] == 0x55) {
        all = b[19] | (uint32_t)b[20] << 8;
        if (!all) all = b[32] | (uint32_t)b[33] << 8 | (uint32_t)b[34] << 16 | (uint32_t)b[35] << 24;
    }
    free(b);
    return all > n ? all : n;
}
static bool card_get(uint32_t n, uint8_t *p) { UINT k; if (((FSIZE_t)n + 1) * 512 > f_size(&card)) { memset(p, 0, 512); return true; } return f_lseek(&card, (FSIZE_t)n * 512) == FR_OK && f_read(&card, p, 512, &k) == FR_OK && k == 512; }
static bool card_set(uint32_t n, const uint8_t *p)
{
    UINT k;
    card_dirty = true;
    return f_lseek(&card, (FSIZE_t)n * 512) == FR_OK && f_write(&card, p, 512, &k) == FR_OK && k == 512;
}

static bool file_is(const char *name, FSIZE_t size) { FILINFO f; return f_stat(name, &f) == FR_OK && (!size || f.fsize == size); }
bool gs_there(void) { return file_is(gs_rom, 32768); }

static const char *mf_rom(void)
{
    const int p = zx.model->paging;
    return p == PAGING_48 ? "/spectrum/mf1.rom" : p == PAGING_PLUS3 ? "/spectrum/mf3.rom" : p == PAGING_TIMEX || p == PAGING_SCORPION ? NULL : "/spectrum/mf128.rom";
}

bool cart_there(int cart)
{
    switch (cart) {
    case CART_DIVMMC: return file_is(esx_rom, 8192) && file_is(esx_card, 0);
    case CART_MULTIFACE: return file_is("/spectrum/mf1.rom", 8192) || file_is("/spectrum/mf128.rom", 8192) || file_is("/spectrum/mf3.rom", 8192);
    case CART_IF1: return file_is(if1_rom, 8192);
    default: return true;
    }
}

/* into the machine that has just been made; what does not fit there is left out */
static int cart_once = -1;                  /* CART_*, for what is opened now, whatever the settings say */
static void plug_cart(void)
{
    static uint8_t *rom;
    const int p = zx.model->paging, cart = cart_once >= 0 ? cart_once : cfg.cart;
    const char *const name = cart == CART_DIVMMC ? esx_rom : cart == CART_IF1 ? if1_rom : cart == CART_MULTIFACE ? mf_rom() : NULL;
    /* a +3 has no use for a divMMC or an Interface 1, a Timex other entries, a Scorpion its own TR-DOS */
    if (!name || keep_rzx || aytune_active() || (cart != CART_MULTIFACE && (p == PAGING_PLUS3 || p == PAGING_TIMEX || p == PAGING_SCORPION))) return;
    if (!rom && !(rom = frank_psram_malloc(8192))) return;
    if (!load_rom(name, rom, 8192)) { printf("cart: no %s on the card\n", name); return; }
    if (cart == CART_MULTIFACE) { multiface_plug(rom); return; }
    if (cart == CART_DIVMMC) {
        if (!card_open) card_open = f_open(&card, esx_card, FA_READ | FA_WRITE) == FR_OK;
        if (!card_open) { printf("divmmc: no %s on the card\n", esx_card); return; }
    }
    zx_trdos(NULL);                         /* the same addresses are its entries */
    if (cart == CART_IF1) if1_plug(rom);
    else divmmc_plug(rom, card_sectors(), card_get, card_set);
}

/* ---- the microdrives: one for each of the browser's drives ---- */

static struct { char path[256]; int wait; bool failed; } mdr[4] FRANK_PSRAM_BSS;
static bool write_mdr(int i) { size_t n; const uint8_t *const p = mdr_data(i, &n); return p && file_put(p, n); }
bool machine_has_if1(void) { return zx.shadow == SHADOW_IF1; }

static void save_mdr(int i)
{
    if (!mdr[i].path[0] || !mdr_changed(i) || mdr[i].failed) return;
    mdr[i].failed = !file_whole(mdr[i].path, write_mdr, i);
    if (!mdr[i].failed) mdr_saved(i);
    else overlay_say("Microdrive %d could NOT be saved", i + 1);
    printf("microdrive %d: %s %s\n", i + 1, mdr[i].failed ? "COULD NOT BE SAVED to" : "saved to", mdr[i].path);
}

static bool insert_mdr(int i, const char *path)
{
    UINT size = 0;
    uint8_t *const p = file_load(path, &size);
    bool ok;
    if (cfg.save_disks) save_mdr(i);
    ok = p && mdr_insert(i, p, size);
    free(p);
    snprintf(mdr[i].path, sizeof mdr[i].path, "%s", ok ? path : "");
    mdr[i].failed = false;
    printf("microdrive %d: %s %s\n", i + 1, path, ok ? "is in" : "refused");
    return ok;
}

void mdr_new(int i)
{
    if (cfg.save_disks) save_mdr(i);
    if (!mdr_insert(i, NULL, 0)) return;
    snprintf(mdr[i].path, sizeof mdr[i].path, "/spectrum/cartridge.mdr");
    file_new_name(mdr[i].path, sizeof mdr[i].path, ".mdr");
    mdr[i].failed = !file_whole(mdr[i].path, write_mdr, i);
    overlay_say(mdr[i].failed ? "Not saved: is the card full?" : "New: FORMAT \"m\";%d;\"name\"", i + 1);
}

static void plug_gs(void)
{
    static uint8_t *rom, *ram;
    static int has;
    const size_t size = cfg.gs == 2 ? 2048 * 1024 : 512 * 1024;
    if (!cfg.gs) { zx.extras &= ~(uint32_t)EXTRA_GS; return; }
    if (zx.extras & EXTRA_GS && has == cfg.gs) return;
    zx.extras &= ~(uint32_t)EXTRA_GS;
    if (has != cfg.gs) {
        gs_unplug();
        free(ram);
        has = 0;
        ram = frank_psram_malloc(size);
        if (!rom) rom = frank_psram_malloc(32768);
        if (!ram || !rom || !load_rom(gs_rom, rom, 32768) || !gs_plug(rom, ram, size)) {
            printf("gs: no %s on the card, or no memory\n", gs_rom);
            return;
        }
        has = cfg.gs;
    }
    zx.extras |= EXTRA_GS;
    extra_reset();
}

void plug_extras(void)
{
    const bool clone = zx.model->paging == PAGING_SCORPION || (zx.model->paged && !zx.model->contend_t);
    zx.extras &= ~(uint32_t)(EXTRA_DAC | EXTRA_SAA | EXTRA_MOUSE | EXTRA_ULAPLUS | EXTRA_PRINTER | EXTRA_ZIFI);
    if (cfg.dac == DAC_ON || (cfg.dac == DAC_CLONES && clone)) zx.extras |= EXTRA_DAC;
    if (cfg.saa) zx.extras |= EXTRA_SAA;
    if (cfg.mouse) zx.extras |= EXTRA_MOUSE;
    if (cfg.plus) zx.extras |= EXTRA_ULAPLUS;
    if (cfg.printer) zx.extras |= EXTRA_PRINTER;
    if (cfg.zifi && online_there() && zifi_open()) zx.extras |= EXTRA_ZIFI;
    else zifi_close();
    plug_gs();
}

/* what esxDOS wrote is in the card's directory, too, a second later */
void extras_tick(void)
{
    static int wait;
    static uint32_t before[4];
    if (cfg.save_disks) for (int i = 0; i < 4; i++) {
        if (!mdr_changed(i)) { before[i] = 0; continue; }
        if (++before[i] >= 150 && !(before[i] % 150)) save_mdr(i);      /* three seconds after it began; and again */
    }
    if (!card_dirty || ++wait < 50) return;
    wait = 0;
    card_dirty = false;
    f_sync(&card);
}

bool start_model(int model)
{
    static uint8_t *big;                    /* a Scorpion's 64 KB, or its ProfROM's 256 */
    const zx_model_t *const m = &zx_models[model];
    const char *const name = rom_name(model);
    uint8_t *const rom = machine_rom;
    const uint8_t *from = rom;
    bool prof = false;

    if (m->ram_banks > 8 && !zx_more && !(zx_more = frank_psram_malloc(56 * 16384))) {
        printf("%s: needs PSRAM\n", m->name);
        return false;
    }
    switch (model) {
    case ZX_48: memcpy(rom, rom_48, 16384); break;
    case ZX_PLUS2: memcpy(rom, rom_plus2, 32768); break;
    case ZX_PLUS2A: case ZX_PLUS3: from = rom_plus3; break;
    case ZX_TC2048: case ZX_TC2068: {
        static uint8_t *other;              /* the machine that is there still has its own in rom[] */
        if (!other) other = frank_psram_malloc(24576);
        if (!other || !load_rom(name, other, m->rom_k * 1024u)) { printf("%s: no %s on the card\n", m->name, name); return false; }
        memcpy(rom, other, m->rom_k * 1024u);
        break;
    }
    case ZX_SCORPION: case ZX_SCORPIONTP:
        if (!big && !(big = frank_psram_malloc(256 * 1024))) { printf("%s: needs PSRAM\n", m->name); return false; }
        prof = model == ZX_SCORPIONTP && load_rom("/spectrum/profrom.rom", big, 256 * 1024);
        if (!prof && !load_rom(name, big, 65536)) { printf("%s: no %s on the card\n", m->name, name); return false; }
        from = big;
        break;
    case ZX_128: memcpy(rom, rom_128, 32768); break;
    default:                                /* the Pentagon's own has TR-DOS in its menu */
        if (!load_rom("/spectrum/pentagon.rom", rom, sizeof machine_rom)) memcpy(rom, rom_128, 32768);
        break;
    }
    tape_play(false);
    aytune_close();
    history_hole();                         /* ends a recording */
    history_forget();
    if (!keep_rzx) rzx_close();
    zx_init(model, from);
    debug_drop();
    machine_model = model;
    zx.profrom = prof;
    zx.issue2 = cfg.issue2;
    zx_set_late(cfg.late || m->late);
    zx_map();
    memset(buffers[0] + ZX_PICTURE, 0, ZX_FB - ZX_PICTURE);
    memset(buffers[1] + ZX_PICTURE, 0, ZX_FB - ZX_PICTURE);
    find_trdos();
    plug_extras();
    plug_cart();
    zx.if2 = NULL;
    if2_name[0] = 0;
    szx_if2 = model == ZX_48 ? machine_rom + 16384 : NULL;
    frank_video_fit_frame((uint32_t)((uint64_t)zx.frame_t * 1000000000u / m->cpu_hz));
    return true;
}

bool machine_has_trdos(void) { return !zx.model->fdc && (has_trdos || zx.trdos); }

/* on the machine that is there; a tune is none */
void machine_boot_trdos(void)
{
    rzx_close();
    if (aytune_active()) start_model(ZX_PENTAGON);
    else if (zx.if2 || zx.shadow == SHADOW_DIVMMC || zx.shadow == SHADOW_IF1) {     /* they have its place: without them, this once */
        cart_once = CART_NONE;
        start_model(machine_model);
        cart_once = -1;
    }
    find_trdos();
    tape_play(false);
    history_hole();
    if (zx.trdos) zx_trdos_boot();
    else printf("boot: no /spectrum/trdos.rom on the card\n");
}

/* an Interface 2's: 16 KB where the ROM is; one of 8 is there twice */
static bool insert_if2(const char *path)
{
    UINT size = 0;
    uint8_t *const p = file_load(path, &size);
    const bool ok = p && (size == 16384 || size == 8192) && start_model(ZX_48);
    if (ok) {
        memcpy(machine_rom + 16384, p, size);
        if (size == 8192) memcpy(machine_rom + 24576, p, size);
        zx_trdos(NULL);
        if (zx.shadow) shadow_unplug();
        zx.if2 = machine_rom + 16384;
        snprintf(if2_name, sizeof if2_name, "%s", path);
        zx_reset();
        history_forget();
    }
    free(p);
    printf("open: %s %s\n", path, ok ? "runs" : "refused");
    return ok;
}

void machine_reset(void)
{
    char name[256];
    snprintf(name, sizeof name, "%s", if2_name);
    if (!name[0] || !insert_if2(name)) start_model(machine_model);
}

void machine_button(void)
{
    if (rzx_active()) return;
    if (zx_button()) { zx_nmi(); history_hole(); }
    else overlay_say("No button: see Settings, Extras");
}

/* its reset, not shown, until it listens to the keys */
static void warm_up(void)
{
    const int n = zx.model->paging == PAGING_SCORPION || zx.model->paging == PAGING_TIMEX ? 300 : zx.model->paging == PAGING_PLUS3 ? 200 : 100;
    memset(zx.keys, 0x1F, sizeof zx.keys);
    for (int i = 0; i < n; i++) {
        zx_frame();
        if (!(i & 31)) frank_watchdog_feed();
    }
}

/* ---- files in -------------------------------------------------------------------------------- */

uint8_t *file_load(const char *name, UINT *size)
{
    FIL f;
    uint8_t *p = NULL;
    if (f_open(&f, name, FA_READ) != FR_OK) return NULL;
    if (f_size(&f) && f_size(&f) < 8u << 20 && (p = frank_psram_malloc((size_t)f_size(&f)))
        && (f_read(&f, p, (UINT)f_size(&f), size) != FR_OK || *size != f_size(&f))) {
        free(p);
        p = NULL;
    }
    f_close(&f);
    return p;
}

static void eject_disk(int i, bool three)
{
    if (three) { plus3_eject(i); plus3[i].path[0] = 0; }
    else { disk_eject(i); beta[i].path[0] = 0; }
}

bool insert_disk(int drive, const char *path)
{
    const bool three = zxinfo_kind(path) == ZXF_DSK;
    UINT size = 0;
    uint8_t *p;
    bool ok;
    FILINFO f;

    if (drive < 0 || drive >= (three ? 2 : DISK_DRIVES)) return false;
    disks_save();                           /* before the memory of what is there is gone */
    eject_disk(drive, three);
    if (!(p = file_load(path, &size))) { printf("disk: cannot read %s\n", path); return false; }
    ok = three ? plus3_insert(drive, p, size) : disk_insert(drive, path, p, size);
    free(p);
    if (ok) {
        if (three) snprintf(plus3[drive].path, sizeof plus3[drive].path, "%s", path);
        else {
            snprintf(beta[drive].path, sizeof beta[drive].path, "%s", path);
            if (f_stat(path, &f) == FR_OK && (f.fattrib & AM_RDO)) disk[drive].protect = true;
        }
    }
    printf("disk %c: %s %s\n", 'A' + drive, path, ok ? "is in" : "refused");
    return ok;
}

/* In TR-DOS, a disk without a "boot": its one program is run by its name, typed as one would. */
static void run_disk(const char *path)
{
    static const char symbols[] = "!1@2#3$4%5&6'7(8)9_0-j+k=l:z?c/v*b,n.m;o<r>t";
    zxinfo_t *const z = frank_psram_malloc(sizeof *z);
    char t[40] = "|r^p";
    size_t n = strlen(t);
    UINT size = 0;
    uint8_t *const p = file_load(path, &size);
    if (z && p) {
        zxinfo_parse(z, path, p, size, size, machine_rom + 0x3D00);
        bool known = true;
        z->run[8] = 0;
        for (int i = 7; i >= 0 && z->run[i] == ' '; i--) z->run[i] = 0;
        for (const char *c = z->run; *c; c++) {
            const char *const s = strchr(symbols, *c);
            if (*c >= 'A' && *c <= 'Z') { t[n++] = '_'; t[n++] = (char)(*c + 32); }
            else if ((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == ' ') t[n++] = *c;
            else if (s && !((s - symbols) & 1)) { t[n++] = '^'; t[n++] = s[1]; }
            else known = false;
        }
        snprintf(t + n, sizeof t - n, "^p/");
        if (z->programs == 1 && known && z->run[0]) keys_type(t, false);
        else if (z->programs > 0) overlay_say("No boot on this disk: LIST, then RUN \"name\"");
    }
    free(p);
    free(z);
}

static bool insert_tape(const char *path)
{
    UINT size = 0;
    uint8_t *const p = file_load(path, &size);
    bool ok;
    if (!p) { printf("tape: cannot read %s\n", path); return false; }
    tape_eject();
    free(tape_data);
    tape_data = p;
    tape_size = size;
    ok = tape_insert(p, size);
    snprintf(tape_path, sizeof tape_path, "%s", ok ? path : "");
    printf("tape: %s %s\n", path, ok ? "is in" : "refused");
    return ok;
}

/* reset, and what one has to press for a tape to load */
static void run_tape(void)
{
    if (aytune_active() || !start_model(machine_model)) start_model(ZX_128);
    warm_up();
    if (zx.model->paging == PAGING_SCORPION) keys_type("_6_6_6/@@j^p^p/", true);     /* its menu has 48 BASIC, but no tape */
    else keys_type(zx.model->paging == PAGING_48 || zx.model->paging == PAGING_TIMEX ? "j^p^p/" : "/", true);
}

/* a recording: its snapshot is inside, or a file beside it. That one's name, or, if nothing is said about it,
 * the recording's own as far as one is called that: "eagles-nest.z80" for "eagles-nest-1-hard.rzx" */
static uint8_t *beside(const char *path, char name[64], UINT *size)
{
    static char full[300] FRANK_PSRAM_BSS;
    static const char *const ends[] = { ".z80", ".szx", ".sna" };
    char *slash, *end;
    uint8_t *p;
    snprintf(full, sizeof full - 64, "%s", path);
    slash = strrchr(full, '/');
    if (!slash) return NULL;
    if (name[0]) { snprintf(slash + 1, 64, "%s", name); return file_load(full, size); }
    for (end = strrchr(slash, '.'); end && end > slash + 1;) {
        for (int i = 0; i < 3; i++) {
            strcpy(end, ends[i]);
            if ((p = file_load(full, size))) { snprintf(name, 64, "a%s", ends[i]); return p; }
        }
        for (*end = 0, end = NULL; !end;) {         /* without its last word */
            char *const last = strrchr(slash + 1, '-'), *const other = strrchr(slash + 1, ' ');
            end = last > other ? last : other;
            break;
        }
    }
    return NULL;
}

static bool open_rzx(const char *path)
{
    static char name[64];
    UINT size = 0;
    size_t n = 0;
    const uint8_t *snap = NULL;
    uint8_t *own = NULL, *const p = file_load(path, &size);
    int kind, model;
    bool ok = p && rzx_open(p, size);
    if (!ok) return false;
    kind = rzx_snapshot(name, &snap, &n);
    if (kind == RZX_BESIDE || kind == RZX_NONE) {
        if ((snap = own = beside(path, name, &size))) n = size;
    }
    if (snap) {
        model = snapshot_model(name, snap, n);
        keep_rzx = true;
        ok = model >= 0 && start_model(model) && snapshot_load(name, snap, n);
        keep_rzx = false;
    } else ok = kind == RZX_NONE;           /* from what the machine is doing now, then */
    free(own);
    ok = ok && rzx_start();
    if (!ok) { overlay_say(kind == RZX_BESIDE ? "%s is not beside it" : "This recording cannot be played", name); rzx_close(); }
    printf("rzx: %s: %s, %u frames, %s\n", path, rzx_creator(), rzx_frames(), ok ? "plays" : "refused");
    return ok;
}

static bool open_other(const char *path, zxf_kind_t k)
{
    static uint8_t *kept;                   /* a tune's or a cartridge's, for as long as it is in */
    UINT size = 0;
    uint8_t *const p = file_load(path, &size);
    bool ok = false;

    if (!p) { printf("open: cannot read %s\n", path); return false; }
    if (k == ZXF_AY || k == ZXF_DCK) {
        ok = start_model(k == ZXF_AY ? ZX_128 : ZX_TC2068);
        if (ok) {
            free(kept);
            kept = p;
            ok = k == ZXF_AY ? aytune_open(p, size, machine_rom, rom_48 + 0x3D00) : cartridge_insert(p, size);
            if (!ok) start_model(cfg.model);
        } else free(p);
    } else {
        const int model = snapshot_model(path, p, size);
        ok = model >= 0 && start_model(model) && snapshot_load(path, p, size);
        free(p);
    }
    printf("open: %s %s\n", path, ok ? "runs" : "refused");
    return ok;
}

bool open_file(const char *path, bool run)
{
    const zxf_kind_t k = zxinfo_kind(path);
    char name[256];
    bool ok;

    snprintf(name, sizeof name, "%s", path);    /* it may be last_file, or one of the drives' */
    if (k == ZXF_OTHER) { printf("open: what is %s?\n", name); return false; }
    if (k == ZXF_POK) {
        ok = cheats_open(name);
        overlay_say(ok ? "%d cheats: they are in the menu" : "No cheats in it", cheats.cheats);
        return ok;
    }
    if (k == ZXF_ROM) {
        disks_save();
        ok = insert_if2(name);
    } else if (k == ZXF_MDR) {
        const bool there = cart_there(CART_IF1);
        if (!there) overlay_say("It needs /spectrum/if1.rom");
        if (there && (run || zx.shadow != SHADOW_IF1)) {
            cart_once = CART_IF1;
            start_model(zx.model->paging == PAGING_48 && !aytune_active() ? machine_model : ZX_48);
            cart_once = -1;
        }
        ok = there && insert_mdr(run ? 0 : cfg.drive & 3, name);
        if (ok && run) { warm_up(); keys_type("r/", false); }       /* RUN: it loads "run" from drive 1 */
    } else if (k == ZXF_RZX) {
        disks_save();
        ok = open_rzx(name);
    } else if (k == ZXF_TAP) {
        ok = insert_tape(name);
        if (ok && run) run_tape();
    } else if (k == ZXF_DSK) {
        ok = insert_disk(0, name);
        if (ok && run) {
            start_model(ZX_PLUS3);
            warm_up();
            keys_type("/", false);              /* its Loader */
        }
    } else if (zxinfo_is_disk(k)) {
        ok = insert_disk(0, name);
        if (ok && run) {
            /* a 128 or +2 that is there stays: some demos are for its timing */
            if (!zx.model->paged || zx.model->fdc || aytune_active() || zx.model->paging == PAGING_PLUS3) start_model(ZX_PENTAGON);
            machine_boot_trdos();
            run_disk(name);
        }
    } else {
        disks_save();
        ok = open_other(name, k);
    }
    if (ok) {
        snprintf(last_file, sizeof last_file, "%s", name);
        cheats_find(name);
    }
    return ok;
}

void tape_out(void) { tape_eject(); tape_path[0] = 0; }
void disks_out(void)
{
    disks_save();
    for (int i = 0; i < DISK_DRIVES; i++) eject_disk(i, false);
    for (int i = 0; i < 2; i++) eject_disk(i, true);
}

bool machine_tape(void) { return tape_path[0]; }
const char *machine_tape_name(void) { return tape_path[0] ? strrchr(tape_path, '/') + 1 : ""; }
int machine_tape_blocks(void) { return tape_path[0] ? tape_blocks(tape_data, tape_size) : 0; }
const char *machine_tape_block(int i)
{
    static tape_block_t b;
    return tape_block(tape_data, tape_size, i, &b) ? b.text : "";
}

bool machine_disks(void)
{
    if (machine_has_if1()) return false;
    for (int i = 0; i < DISK_DRIVES; i++) if (beta[i].path[0]) return true;
    return plus3[0].path[0] || plus3[1].path[0];
}

const char *file_where(const char *path)
{
    static char text[24];
    if (!strcmp(path, tape_path)) return "In the tape recorder";
    for (int i = 0; i < DISK_DRIVES; i++) if (!strcmp(path, beta[i].path) || (i < 2 && !strcmp(path, plus3[i].path))) {
        snprintf(text, sizeof text, "In drive %c", 'A' + i);
        return text;
    }
    return NULL;
}

const char *drive_text(int i)
{
    static char text[64];
    const bool three = zx.model->fdc;
    if (machine_has_if1()) {
        const char *const s = strrchr(mdr[i].path, '/');
        snprintf(text, sizeof text, "%.32s%s", s ? s + 1 : "empty", !mdr_changed(i) ? "" : mdr[i].failed ? " (NOT SAVED)" : " (changed)");
        return text;
    }
    const char *const path = three ? (i < 2 ? plus3[i].path : "") : beta[i].path, *const slash = strrchr(path, '/');
    const bool changed = three ? i < 2 && plus3_changed(i) : beta_changed(i);
    if (!path[0]) return "empty";
    snprintf(text, sizeof text, "%.32s%s", slash ? slash + 1 : path,
             !changed ? "" : (three ? plus3[i].failed : beta[i].failed) ? " (NOT SAVED)" : " (changed)");
    return text;
}

/* ---- the console ------------------------------------------------------------------------------- */

static void cmd_disk(const char *a)
{
    int drive = 0;
    if (away()) return;
    if (a[0] && (!a[1] || a[1] == ' ')) { drive = (a[0] | 32) - 'a'; a += a[1] ? 2 : 1; }
    if (drive < 0 || drive >= DISK_DRIVES) return;
    if (*a == '-') { disks_save(); eject_disk(drive, zx.model->fdc && drive < 2); }
    else if (*a) insert_disk(drive, a);
    for (int i = 0; i < DISK_DRIVES; i++) printf("%c: %s\n", 'A' + i, drive_text(i));
}

static void cmd_boot(const char *a) { (void)a; if (!away()) machine_boot_trdos(); }
static void cmd_open(const char *a) { if (!away()) open_file(a, true); }

static void cmd_model(const char *a)
{
    if (*a && away()) return;
    for (int i = 0; i < ZX_MODELS; i++) if (!strcmp(a, zx_models[i].id)) { if (start_model(i)) cfg.model = i; break; }
    printf("model: %s\n", zx.model->name);
}

/* DIR, and below it as far as three levels: files with their sizes */
static void list(char *path, size_t room, int depth)
{
    FFDIR d;
    FILINFO *const f = frank_psram_malloc(sizeof *f);
    const size_t n = strlen(path);

    if (!f) return;
    if (f_opendir(&d, path) == FR_OK) {
        while (f_readdir(&d, f) == FR_OK && f->fname[0]) {
            if (f->fname[0] == '.') continue;
            frank_watchdog_feed();
            snprintf(path + n, room - n, "/%s", f->fname);
            if (!(f->fattrib & AM_DIR)) printf("%8lu %s\n", (unsigned long)f->fsize, path);
            else if (depth) list(path, room, depth - 1);
            else printf("         %s/\n", path);
            path[n] = 0;
        }
        f_closedir(&d);
    }
    free(f);
}

static void cmd_ls(const char *a)
{
    static char path[256];
    snprintf(path, sizeof path, "%s", *a == '/' && a[1] ? a : "");
    list(path, sizeof path, *path ? 3 : 0);
}

/* what a whole transfer over the serial line would show, in a moment: compare with crc32 of the file there */
static void cmd_crc(const char *a)
{
    static uint8_t part[4096] FRANK_PSRAM_BSS;
    FIL f;
    UINT n;
    uint32_t c = 0xFFFFFFFFu, size;
    if (f_open(&f, a, FA_READ) != FR_OK) { printf("crc: cannot read %s\n", a); return; }
    size = (uint32_t)f_size(&f);
    while (f_read(&f, part, sizeof part, &n) == FR_OK && n) {
        frank_watchdog_feed();
        for (UINT i = 0; i < n; i++) {
            c ^= part[i];
            for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
        }
    }
    f_close(&f);
    printf("crc: %08lx, %lu bytes\n", (unsigned long)~c, (unsigned long)size);
}

static void cmd_del(const char *a) { printf("del: %s\n", *a && f_unlink(a) == FR_OK ? "ok" : "no"); }

/* the same run as tests/test_lockstep.c, without its tape and sound: a line for a line */
static void cmd_selftest(const char *a)
{
    uint32_t hash = 2166136261u;
    int model = zx.model->paged ? ZX_128 : ZX_48;
    if (away()) return;
    for (int i = 0; i < ZX_MODELS; i++) if (!strcmp(a, zx_models[i].id)) model = i;
    if (!start_model(model)) return;
    zx_set_late(zx.model->late);
    for (int i = 0; i < 300; i++) {
        memset(zx.keys, 0x1F, sizeof zx.keys);
        zx.kempston = 0;
        if (i >= 200 && i < 206) zx.keys[6] &= (uint8_t)~1;
        zx_frame();
        for (unsigned j = 0; j < ZX_PICTURE; j++) hash = (hash ^ zx.fb[j]) * 16777619u;
        if (i % 100 == 99) {
            for (unsigned j = 0; j < sizeof zx_ram; j++) hash = (hash ^ ((const uint8_t *)zx_ram)[j]) * 16777619u;
            printf("selftest %s %d %08lx pc %04x t %d\n", zx.model->id, i + 1, (unsigned long)hash, zx.cpu.pc.w, zx.t);
            frank_watchdog_feed();
        }
    }
}

void machine_commands(void)
{
    frank_console_add("open", cmd_open, "FILE: load and run a TAP, TZX, PZX, CSW, SNA, Z80, SZX, TRD, SCL, FDI, UDI, DSK, DCK or AY from the card");
    frank_console_add("disk", cmd_disk, "[A-D] [FILE|-]: into a drive, or out of it; what is in them");
    frank_console_add("boot", cmd_boot, "reset, into TR-DOS");
    frank_console_add("ls", cmd_ls, "[DIR]: the card's root, or a directory and what is below it");
    frank_console_add("crc", cmd_crc, "FILE: its CRC-32 and size");
    frank_console_add("del", cmd_del, "FILE: off the card");
    frank_console_add("model", cmd_model, "48|128|plus2|plus2a|plus3|pentagon[512|1024]|scorpion[tp]|tc2048|tc2068: that machine, from its reset");
    frank_console_add("selftest", cmd_selftest, "300 frames from reset: checksums, as zxrun selftest has them");
}
