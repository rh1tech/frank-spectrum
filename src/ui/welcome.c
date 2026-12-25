/*
 * frank-spectrum — the welcome screen (see welcome.h)
 *
 * The model, in centimetres: the Spectrum's low case, its top rising to the
 * back, forty raised keys in their staggered rows, the four stripes across the
 * corner; the cassette recorder beside it, with its speaker, its row of keys
 * and a cassette whose reels turn; the lead between them. A few hundred edges,
 * turned about the vertical and seen from a little above, in perspective.
 * frank-cpc's wireframe renderer.
 *
 * The page is composed in ui_back and put on screen once. The edges are drawn
 * there too, anti-aliased (Wu's lines through 16-step ramps from the black
 * paper), each frame's first erased by drawing them again as paper. The box
 * that changed is then copied to the screen in the vertical blank: lines drawn
 * straight on the screen's rows flicker. The border is whole rows of one
 * colour, so that goes straight there.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "welcome.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ui_core.h"

#define FRAMES 450
#define SX0 32          /* the paper in its border */
#define SY0 24
#define SX1 608
#define SY1 456
#define AX0 40          /* the model's area: nothing else is drawn there */
#define AY0 104
#define AX1 600
#define AY1 380
#define CX 320          /* the model's centre on screen */
#define CY 244
#define FOCAL 1680.0f
#define DIST 190.0f

/* ramps, all from black and all at a multiple of 16: a pixel's low four bits are
 * how much of its edge it has. The last four lend the palette of others that are
 * not used here. */
#define R_CASE ART_BASE
#define R_KEYS (ART_BASE + 16)
#define R_DECK (ART_BASE + 32)
#define R_STRIPES 64
#define C_PAPER C_BG

/* ---- the model ---- */

#define MAX_V 900
#define MAX_E 640
/* the model and its projections: the menus' own, in PSRAM (ui_hal.h) */
static float vx[MAX_V] UI_PSRAM_BSS, vy[MAX_V] UI_PSRAM_BSS, vz[MAX_V] UI_PSRAM_BSS;
static uint16_t ea[MAX_E] UI_PSRAM_BSS, eb[MAX_E] UI_PSRAM_BSS;
static uint8_t eramp[MAX_E] UI_PSRAM_BSS;
static int nv, ne;

static int vert(float x, float y, float z) {
    if (nv >= MAX_V) return 0;
    vx[nv] = x, vy[nv] = y, vz[nv] = z;
    return nv++;
}
static void edge(int a, int b, uint8_t ramp) {
    if (ne >= MAX_E) return;
    ea[ne] = (uint16_t)a, eb[ne] = (uint16_t)b, eramp[ne] = ramp;
    ne++;
}
static void seg(float x0, float y0, float z0, float x1, float y1, float z1, uint8_t r) {
    const int a = vert(x0, y0, z0);
    edge(a, vert(x1, y1, z1), r);
}
/* a quad from four points */
static void quad(int a, int b, int c, int d, uint8_t r) { edge(a, b, r), edge(b, c, r), edge(c, d, r), edge(d, a, r); }
/* a flat one at height y */
static void flat(float x0, float x1, float z0, float z1, float y, uint8_t r) {
    const int a = vert(x0, y, z0), b = vert(x1, y, z0), c = vert(x1, y, z1), d = vert(x0, y, z1);
    quad(a, b, c, d, r);
}

/* the Spectrum: 23.3 wide, 14.4 deep; z grows towards the front */
#define SW 23.3f
#define SD 14.4f
static float top_at(float z) { return 1.5f + (SD - z) / SD * 1.5f; }

static void key(float x0, float x1, float z0, float z1) {
    const float up = 0.35f;
    const int a = vert(x0, top_at(z1) + up, z1), b = vert(x1, top_at(z1) + up, z1);
    const int c = vert(x1, top_at(z0) + up, z0), d = vert(x0, top_at(z0) + up, z0);
    quad(a, b, c, d, R_KEYS);
    edge(a, vert(x0, top_at(z1), z1), R_KEYS);
    edge(b, vert(x1, top_at(z1), z1), R_KEYS);
}

/* the recorder: 13 wide, 21 deep */
#define DX (SW + 3.2f)
#define DW 13.0f
#define DZ0 -3.5f
#define DZ1 17.5f
#define DH 4.6f
#define REEL_R 1.15f
static int reel_v[2];   /* its spokes' first vertices */
static float mid_x, mid_y, mid_z;

static void build(void) {
    nv = ne = 0;
    /* the case: five points a side, the edge at the front rounded off */
    int p[2][5];
    for (int s = 0; s < 2; s++) {
        const float x = s ? SW : 0;
        p[s][0] = vert(x, 0.2f, SD - 0.4f);
        p[s][1] = vert(x, 0.9f, SD);
        p[s][2] = vert(x, top_at(SD - 0.7f), SD - 0.7f);
        p[s][3] = vert(x, top_at(0), 0);
        p[s][4] = vert(x, 0.2f, 0);
        for (int i = 0; i < 5; i++) edge(p[s][i], p[s][(i + 1) % 5], R_CASE);
    }
    for (int i = 0; i < 5; i++) edge(p[0][i], p[1][i], R_CASE);
    /* the plate behind the keys, where the name is */
    seg(0, top_at(2.9f), 2.9f, SW, top_at(2.9f), 2.9f, R_CASE);
    /* the keys: 1 to 0, Q to P, A to ENTER, CAPS SHIFT to SPACE */
    static const float off[4] = {0.0f, 0.95f, 1.45f, 0.0f};
    for (int r = 0; r < 4; r++)
        for (int k = 0; k < 10; k++) {
            const float z = 4.0f + (float)r * 2.35f;
            float x0 = 1.1f + off[r] + (float)k * 1.93f, x1 = x0 + 1.3f;
            if (r == 3) {
                x0 = k ? 1.1f + 2.4f + (float)(k - 1) * 1.93f : 1.1f;
                x1 = k == 0 ? x0 + 1.8f : k == 9 ? x0 + 2.0f : x0 + 1.3f;
            }
            key(x0, x1, z, z + 1.0f);
        }
    /* the stripes: from the right edge down to the front */
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 2; j++) {
            const float a = 1.0f + (float)i * 0.85f + (float)j * 0.42f;   /* how far in from the corner */
            const float z = SD - 0.75f - a * 2.4f, x = SW - a;
            seg(SW, top_at(z), z, x, top_at(SD - 0.75f), SD - 0.75f, (uint8_t)(R_STRIPES + (3 - i) * 16));
        }
    /* the recorder's box */
    {
        const float x[2] = {DX, DX + DW};
        int q[2][4];
        for (int s = 0; s < 2; s++) {
            q[s][0] = vert(x[s], 0, DZ1);
            q[s][1] = vert(x[s], DH, DZ1);
            q[s][2] = vert(x[s], DH, DZ0);
            q[s][3] = vert(x[s], 0, DZ0);
            for (int i = 0; i < 4; i++) edge(q[s][i], q[s][(i + 1) % 4], R_DECK);
        }
        for (int i = 0; i < 4; i++) edge(q[0][i], q[1][i], R_DECK);
    }
    /* its speaker, its keys, its lid and the cassette under it */
    for (int i = 0; i < 7; i++) seg(DX + 1.5f, DH, DZ0 + 1.2f + (float)i * 0.75f, DX + DW - 1.5f, DH, DZ0 + 1.2f + (float)i * 0.75f, R_DECK);
    for (int i = 0; i < 6; i++) flat(DX + 0.8f + (float)i * 1.95f, DX + 2.45f + (float)i * 1.95f, DZ1 - 2.8f, DZ1 - 0.5f, DH + 0.3f, i == 1 ? R_KEYS : R_DECK);
    flat(DX + 0.8f, DX + DW - 0.8f, 3.6f, 13.6f, DH, R_DECK);
    flat(DX + 1.5f, DX + DW - 1.5f, 5.2f, 11.6f, DH, R_KEYS);
    for (int r = 0; r < 2; r++) {
        const float x = DX + DW / 2 + (r ? 2.1f : -2.1f), z = 8.2f;
        const int first = nv;
        for (int i = 0; i < 12; i++) vert(x + REEL_R * cosf((float)i * 0.5236f), DH, z + REEL_R * sinf((float)i * 0.5236f));
        for (int i = 0; i < 12; i++) edge(first + i, first + (i + 1) % 12, R_KEYS);
        reel_v[r] = nv;
        for (int i = 0; i < 6; i++) vert(x, DH, z);
        for (int i = 0; i < 3; i++) edge(reel_v[r] + i * 2, reel_v[r] + i * 2 + 1, R_CASE);
    }
    /* the lead: from behind the Spectrum round to the recorder's side */
    {
        int was = vert(17.0f, 1.2f, 0);
        for (int i = 1; i <= 10; i++) {
            const float t = (float)i / 10, u = 1 - t;
            const float x = u * u * 17.0f + 2 * u * t * 21.0f + t * t * DX, z = 2 * u * t * -7.0f + t * t * 1.0f;
            const int now = vert(x, u * u * 1.2f + t * t * 2.0f, z);
            edge(was, now, R_CASE);
            was = now;
        }
    }
    /* the whole thing about its middle */
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    for (int i = 0; i < nv; i++) {
        const float v[3] = {vx[i], vy[i], vz[i]};
        for (int k = 0; k < 3; k++) lo[k] = fminf(lo[k], v[k]), hi[k] = fmaxf(hi[k], v[k]);
    }
    mid_x = (lo[0] + hi[0]) / 2, mid_y = (lo[1] + hi[1]) / 2, mid_z = (lo[2] + hi[2]) / 2;
    for (int i = 0; i < nv; i++) vx[i] -= mid_x, vy[i] -= mid_y, vz[i] -= mid_z;
}

/* the reels' spokes at angle a */
static void turn_reels(float a) {
    for (int r = 0; r < 2; r++)
        for (int i = 0; i < 6; i++) {
            const float at = a + (float)(i / 2) * 2.0944f, d = i & 1 ? REEL_R : REEL_R * 0.35f;
            vx[reel_v[r] + i] = DX + DW / 2 + (r ? 2.1f : -2.1f) + d * cosf(at) - mid_x;
            vz[reel_v[r] + i] = 8.2f + d * sinf(at) - mid_z;
        }
}

/* ---- drawing in ui_back ---- */

static float px[MAX_V] UI_PSRAM_BSS, py[MAX_V] UI_PSRAM_BSS, pz[MAX_V] UI_PSRAM_BSS;   /* this frame's projection */
static float ox0[MAX_E] UI_PSRAM_BSS, oy0[MAX_E] UI_PSRAM_BSS, ox1[MAX_E] UI_PSRAM_BSS,
    oy1[MAX_E] UI_PSRAM_BSS;   /* the last frame's edges */
static bool drawn;

static void project(float yaw, float pitch) {
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    for (int i = 0; i < nv; i++) {
        const float x = vx[i] * cy + vz[i] * sy, z = -vx[i] * sy + vz[i] * cy;
        const float y = vy[i] * cp - z * sp, d = vy[i] * sp + z * cp;   /* d: towards the viewer */
        const float k = FOCAL / (DIST - d);
        px[i] = CX + x * k;
        py[i] = CY - y * k;
        pz[i] = d;
    }
}

/* coverage a (0..15) of ramp at x, y: a pixel keeps the most it has of any;
 * erasing (a < 0) puts the paper back */
static void plot(int x, int y, uint8_t ramp, int a) {
    if (x < AX0 || x >= AX1 || y < AY0 || y >= AY1) return;
    uint8_t *p = ui_back + y * GFX_W + x;
    if (a < 0) *p = C_PAPER;
    else if (a > (*p & 15)) *p = (uint8_t)(ramp + a);
}

/* Wu's line, at most `level` (1..15); level < 0 erases */
static void wire(float x0, float y0, float x1, float y1, uint8_t ramp, int level) {
    const bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
    if (steep) {
        float t = x0; x0 = y0; y0 = t;
        t = x1; x1 = y1; y1 = t;
    }
    if (x0 > x1) {
        float t = x0; x0 = x1; x1 = t;
        t = y0; y0 = y1; y1 = t;
    }
    const float dx = x1 - x0, g = dx > 0.001f ? (y1 - y0) / dx : 0;
    const int xs = (int)floorf(x0 + 0.5f), xe = (int)floorf(x1 + 0.5f);
    float y = y0 + g * ((float)xs - x0);
    for (int x = xs; x <= xe; x++, y += g) {
        const int iy = (int)floorf(y);
        const float f = y - (float)iy;
        const int a1 = level < 0 ? -1 : (int)((1.0f - f) * (float)level + 0.5f), a2 = level < 0 ? -1 : (int)(f * (float)level + 0.5f);
        if (steep) {
            plot(iy, x, ramp, a1);
            plot(iy + 1, x, ramp, a2);
        } else {
            plot(x, iy, ramp, a1);
            plot(x, iy + 1, ramp, a2);
        }
    }
}

/* the box round the model as projected */
typedef struct {
    int x0, y0, x1, y1;
} box_t;

static box_t bounds(void) {
    float x0 = AX1, y0 = AY1, x1 = AX0, y1 = AY0;
    for (int i = 0; i < nv; i++) {
        x0 = fminf(x0, px[i]), x1 = fmaxf(x1, px[i]);
        y0 = fminf(y0, py[i]), y1 = fmaxf(y1, py[i]);
    }
    const box_t b = {(int)fmaxf(x0 - 2, AX0), (int)fmaxf(y0 - 2, AY0), (int)fminf(x1 + 3, AX1), (int)fminf(y1 + 3, AY1)};
    return b;
}

/* the model turned, in ui_back; the box that changed there */
static box_t frame_draw(float yaw, float pitch) {
    static box_t last;
    if (drawn)
        for (int e = 0; e < ne; e++) wire(ox0[e], oy0[e], ox1[e], oy1[e], 0, -1);
    project(yaw, pitch);
    for (int e = 0; e < ne; e++) {
        const int a = ea[e], b = eb[e];
        /* nearer edges brighter: 15 at the front, 7 at the back */
        const float d = (pz[a] + pz[b]) * 0.5f;
        int lv = 12 + (int)(d * 0.16f);
        lv = lv < 7 ? 7 : lv > 15 ? 15 : lv;
        wire(px[a], py[a], px[b], py[b], eramp[e], lv);
        ox0[e] = px[a], oy0[e] = py[a], ox1[e] = px[b], oy1[e] = py[b];
    }
    const box_t now = bounds(), was = drawn ? last : now;
    last = now;
    drawn = true;
    const box_t b = {now.x0 < was.x0 ? now.x0 : was.x0, now.y0 < was.y0 ? now.y0 : was.y0,
                     now.x1 > was.x1 ? now.x1 : was.x1, now.y1 > was.y1 ? now.y1 : was.y1};
    return b;
}

/* ---- the border ---- */

/* A tape loading: the pilot's red and cyan, wide and slow, then the data's blue
 * and yellow. Rows of a frame from `t`, a frame's place in the tape. */
static void border(int f) {
    static const uint8_t pilot[2] = {ZX_BASE + 2, ZX_BASE + 5}, data[2] = {ZX_BASE + 1, ZX_BASE + 6};
    static uint32_t noise = 1;
    const bool loading = f >= 120 && f < FRAMES - 40, quiet = f < 24 || f >= FRAMES - 40;
    int left = 0, c = 0;
    if (!loading) left = 19 - f * 3 % 38, c = left <= 0, left = left <= 0 ? left + 19 : left;
    for (int y = 0; y < GFX_H; y++) {
        if (!left) {
            c ^= 1;
            if (loading) {
                noise ^= noise << 13, noise ^= noise >> 17, noise ^= noise << 5;
                left = noise & 1 ? 16 : 8;   /* a one is twice a zero */
            } else left = 19;
        }
        left--;
        const uint8_t v = quiet ? C_BLACK : (loading ? data : pilot)[c];
        uint8_t *row = ui_hal_row(y);
        if (y < SY0 || y >= SY1) memset(row, v, GFX_W);
        else memset(row, v, SX0), memset(row + SX1, v, GFX_W - SX1);
    }
}

/* ---- the page ---- */

static void page(const welcome_ctx_t *c) {
    gfx_target(ui_back);
    gfx_fill(0, 0, GFX_W, GFX_H, C_PAPER);
    const char *const name = "FRANK SPECTRUM";
    const int x = SX0 + 24, end = pix_draw(x, 50, name, 4, RAMP_TEXT + 15, NULL, -1, true);
    theme_draw_stripes(end + 8, 44, 11, 44, 22);
    char f[96];
    /* as the machine says who made it, in its own letters */
    pix_draw(x, 396, "\x7F 2026 Mikhail Matveev", 2, RAMP_TEXT + 15, NULL, -1, false);
    snprintf(f, sizeof f, "%s  \xC2\xB7  v%s  \xC2\xB7  %s  \xC2\xB7  rh1.tech", c->board, c->version, c->clocks);
    text_draw(&font_small, x, 434, f, RAMP_MUTED);
    if (c->notice) pix_draw(SX1 - 24 - pix_width(c->notice, 1), 400, c->notice, 1, C_STRIPE, NULL, -1, false);
    else text_draw(&font_small, SX1 - 24 - text_width(&font_small, c->machine, -1), 434, c->machine, RAMP_ACCENT);
}

bool welcome_run(const welcome_ctx_t *c) {
    theme_load_palette();
    pal_ramp(R_CASE, 0, 0xFFFFFFU);
    pal_ramp(R_KEYS, 0, 0x8CB4F0U);
    pal_ramp(R_DECK, 0, 0xB4B4BCU);
    for (int i = 0; i < 4; i++) pal_ramp(R_STRIPES + i * 16, 0, theme_stripes[i]);
    build();
    page(c);
    ui_show(0);
    ui_present();
    ui_input_flush();
    drawn = false;
    bool done = false;
    uint32_t t = ui_hal_ms();
    for (int f = 0; f < FRAMES && !done;) {
        if (ui_input(NULL)) done = true;
        /* a turn in about six seconds, from the front left; a slow nod */
        const float yaw = -0.45f + (float)f * 0.0175f, pitch = 0.52f + 0.06f * sinf((float)f * 0.02f);
        turn_reels((float)f * 0.05f);
        ui_show(f < 16 ? ui_ease_io(f + 1, 16) : 256);
        const box_t b = frame_draw(yaw, pitch);
        ui_hal_wait_vblank();
        border(f);
        ui_copy_rect(b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0);
        /* f in 60ths of a second: a slow frame does not slow the turn */
        const uint32_t now = ui_hal_ms(), n = (now - t + 8) * 60 / 1000;
        f += n ? (int)n : 1;
        t = now;
    }
    ui_fade_out(16);
    return done;
}
