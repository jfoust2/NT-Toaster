/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster panel: see panel.h. */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "panel.h"
#include "switcher_font.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ---- the skin: named pieces, each an RGB picture */
typedef struct { char name[32]; int w, h; unsigned char *rgb; } piece_t;

/* ---- where everything is on each Switcher's screen (716x484 both); the live parts are drawn over the
   background picture at these places, the rest of the screen is the picture */
typedef struct { int x, y, w, h; const char *name, *what; } dead_t;
static const dead_t g_dead31[] = {
    { 60, 246, 90, 20, "SETUP", "the Switcher's configuration screen. NT-Toaster's settings are in the menus and in nt-toaster.ini." },
    { 348, 298, 48, 32, "DV3", "the third framestore bus. NT-Toaster has the card's two banks, DV1 and DV2." },
    { 348, 360, 48, 32, "DV3", "the third framestore bus. NT-Toaster has the card's two banks, DV1 and DV2." },
    { 541, 291, 63, 22, "PAINT", "starts ToasterPaint. Not part of NT-Toaster." },
    { 605, 291, 47, 22, "CG", "starts ToasterCG, the character generator. Not part of NT-Toaster." },
    { 653, 291, 47, 22, "3D", "starts LightWave 3D. Not part of NT-Toaster." },
    { 540, 318, 160, 20, "VT4000 / 100", "the framestore name and number the Switcher loaded by number. NT-Toaster loads by file: LOAD, or right-click DV1 / DV2." },
    { 540, 388, 160, 22, "SUPERIMPOSE", "the overlay source for keying. Keying is not in NT-Toaster yet." },
    { 540, 410, 160, 24, "SUPERIMPOSE", "the overlay's colour and level. Keying is not in NT-Toaster yet." },
};
static const dead_t g_dead20[] = {
    { 44, 233, 60, 38, "PROJECT", "the Toaster 2.0's project and setup button. NT-Toaster's settings are in the menus and in nt-toaster.ini." },
    { 108, 233, 60, 38, "TOASTERPAINT", "starts ToasterPaint. Not part of NT-Toaster." },
    { 172, 233, 60, 38, "CHROMAFX", "starts ChromaFX, the colour-processing effects. Not part of NT-Toaster." },
    { 236, 233, 60, 38, "CG", "starts ToasterCG, the character generator. Not part of NT-Toaster." },
    { 300, 233, 60, 38, "3D", "starts LightWave 3D. Not part of NT-Toaster." },
    { 477, 256, 206, 100, "EFFECT NAME AND FRAMESTORE", "the selected effect's name and number, the framestore load and save buttons and the key direction. The name is in the tip of each crouton." },
    { 505, 315, 24, 20, "DIRECTION", "which way the T-bar takes the picture. NT-Toaster always goes Preview to Program." },
};
typedef struct {
    int cell_x, cell_y, cell_dx, cell_dy, cell_w, cell_h;          /* the effect grid, 8 x 4 */
    int tab_x, tab_y, tab_dx, tab_w, tab_h, ntabs;                /* the page tabs */
    int bus_x, bus_dx, bus_w, bus_h, busp_y, busv_y, bkg_x;        /* the bus rows (bkg_x 0: no BKG button) */
    int take_x, take_y, take_w, take_h, auto_x, auto_y, auto_w, auto_h;
    int spd_x, spd_y, spd_dx, spd_w, spd_h;
    int tbar_x, tbar_y, tbar_w, tbar_h, tbar_travel, slot_x, slot_y, slot_h;   /* handle at rest, its travel, the slot */
    int frz_x, frz_y, frz_w, frz_h;                                /* FREEZE */
    int load_x, load_y, load_w, load_h, save_x, save_y, save_w, save_h;   /* the framestore load and save controls (save_w 0: none on the panel) */
    int tbar_lit;                                                  /* light the handle while an effect runs */
    int buso_y;                                                    /* the Overlay bus row (0: none on this screen) */
    int key_x, key_y, key_w, key_h, clip_x, clip_y, clip_w, clip_h;   /* the luminance key's scissors and clip box */
    const dead_t *dead; int ndead;
    const char *title;
} desc_t;
static const desc_t g_panel31 = {
    61, 44, 80, 50, 78, 50,   237, 246, 32, 32, 20, 9,   60, 48, 48, 32, 298, 360, 0,
    156, 414, 63, 22,  240, 414, 62, 22,   302, 414, 32, 32, 22,
    418, 292, 82, 24, 90,  450, 286, 120,   60, 414, 80, 22,  540, 340, 160, 22,  0, 0, 0, 0,  1,  0,  0, 0, 0, 0, 0, 0, 0, 0,
    g_dead31, (int)(sizeof g_dead31 / sizeof g_dead31[0]), "VIDEO TOASTER 4000 3.1" };
static const desc_t g_panel20 = {
    44, 29, 80, 50, 80, 50,   396, 233, 48, 46, 18, 6,   44, 48, 46, 32, 321, 369, 332,
    523, 358, 64, 30,  523, 393, 64, 30,   588, 393, 32, 30, 30,
    411, 316, 82, 20, 92,  444, 308, 120,   588, 358, 96, 30,  583, 367, 34, 40,  647, 367, 38, 40,  0,  273,  412, 280, 48, 20, 410, 262, 56, 16,
    g_dead20, (int)(sizeof g_dead20 / sizeof g_dead20[0]), "VIDEO TOASTER 2.0" };
static const desc_t *desc(int gen) { return gen ? &g_panel31 : &g_panel20; }

/* the drawn-button palette (the fallback when the skin has no picture of a control) */
#define C_BG     0xFF626060u
#define C_FACE   0xFF909290u
#define C_LIGHT  0xFFD2D2D0u
#define C_DARK   0xFF303030u
#define C_DARK2  0xFF505250u
#define C_BLACK  0xFF000000u
#define C_LIT    0xFFF2E070u
#define C_LIT2   0xFFC2B270u

struct panel {
    piece_t *pieces; int npieces;
    uint32_t litmap[16][2]; int nlit;   /* the skin's lit recolouring: source colour -> lit colour */
    uint32_t bg;                        /* the skin's background grey */
    uint32_t *out;                      /* the buffer being composed */
    panel_hit_t hits[96]; int nhits;
};

static uint32_t rgb_to_argb(const unsigned char *p) { return 0xFF000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }

panel_t *panel_create(void) { panel_t *p = (panel_t *)calloc(1, sizeof *p); if (p) p->bg = C_BG; return p; }
static void free_skin(panel_t *p) { for (int k = 0; k < p->npieces; k++) free(p->pieces[k].rgb); free(p->pieces); p->pieces = NULL; p->npieces = 0; }
void panel_destroy(panel_t *p) { if (!p) return; free_skin(p); free(p); }
int panel_has_skin(const panel_t *p) { return p->npieces > 0; }

static const piece_t *piece(const panel_t *p, const char *name) {
    for (int k = 0; k < p->npieces; k++) if (!strcmp(p->pieces[k].name, name)) return &p->pieces[k];
    return NULL;
}
int panel_load_skin_mem(panel_t *p, const unsigned char *data, size_t len) {
    free_skin(p); p->nlit = 0; p->bg = C_BG;
    if (len < 6 || memcmp(data, "NTS1", 4)) return 0;
    int n = data[4] | (data[5] << 8); size_t at = 6;
    p->pieces = (piece_t *)calloc((size_t)n, sizeof(piece_t)); p->npieces = 0;
    if (!p->pieces) return 0;
    for (int k = 0; k < n; k++) {
        if (at + 36 > len) break;
        const unsigned char *rec = data + at; at += 36;
        piece_t *q = &p->pieces[k];
        memcpy(q->name, rec, 32); q->name[31] = 0; q->w = rec[32] | (rec[33] << 8); q->h = rec[34] | (rec[35] << 8);
        size_t bytes = (size_t)q->w * q->h * 3;
        if (at + bytes > len) break;
        q->rgb = (unsigned char *)malloc(bytes);
        if (!q->rgb) break;
        memcpy(q->rgb, data + at, bytes); at += bytes;
        p->npieces = k + 1;
    }
    const piece_t *m = piece(p, "litmap"), *bg = piece(p, "pal_bg");
    if (m && m->h == 2) for (int k = 0; k < m->w && k < 16; k++) { p->litmap[k][0] = rgb_to_argb(m->rgb + k * 3); p->litmap[k][1] = rgb_to_argb(m->rgb + ((size_t)m->w + k) * 3); p->nlit = k + 1; }
    if (bg) p->bg = rgb_to_argb(bg->rgb);
    return p->npieces;
}
int panel_load_skin(panel_t *p, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { free_skin(p); return 0; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *buf = n > 0 ? (unsigned char *)malloc((size_t)n) : NULL;
    int pieces = 0;
    if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n) pieces = panel_load_skin_mem(p, buf, (size_t)n);
    else free_skin(p);
    free(buf); fclose(f);
    return pieces;
}
int panel_hits(const panel_t *p, const panel_hit_t **hits) { if (hits) *hits = p->hits; return p->nhits; }

/* ---- pixels */
static void p_fill(panel_t *p, int x, int y, int w, int h, uint32_t c) {
    for (int j = y; j < y + h; j++) { if (j < 0 || j >= PANEL_H) continue; for (int i = x; i < x + w; i++) if (i >= 0 && i < PANEL_W) p->out[j * PANEL_W + i] = c; }
}
/* lit = the Switcher's highlight recolouring; dim = faded towards the background (an effect not captured yet) */
enum { BL_OPAQUE, BL_INK, BL_LIT, BL_DIM, BL_LITFACE };   /* LITFACE: lit, but the background around the piece stays */
static uint32_t lit_colour(const panel_t *p, uint32_t c) {
    if (p->nlit) { for (int k = 0; k < p->nlit; k++) if (p->litmap[k][0] == c) return p->litmap[k][1]; return c; }
    switch (c) { case C_LIGHT: return C_LIT; case C_FACE: return C_LIT2; case C_BG: return C_DARK2; case C_BLACK: return C_DARK; default: return c; }
}
static uint32_t dim_colour(const panel_t *p, uint32_t c) {
    unsigned r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255, br = (p->bg >> 16) & 255, bg = (p->bg >> 8) & 255, bb = p->bg & 255;
    return 0xFF000000u | ((r * 2 + br * 3) / 5 << 16) | ((g * 2 + bg * 3) / 5 << 8) | ((b * 2 + bb * 3) / 5);
}
static void p_relight(panel_t *p, int x, int y, int w, int h) {
    for (int j = 0; j < h; j++) { int yy = y + j; if (yy < 0 || yy >= PANEL_H) continue;
        for (int i = 0; i < w; i++) { int xx = x + i; if (xx < 0 || xx >= PANEL_W) continue; p->out[yy * PANEL_W + xx] = lit_colour(p, p->out[yy * PANEL_W + xx]); } }
}
static void p_blit(panel_t *p, const piece_t *q, int x, int y, int mode) {
    if (!q) return;
    for (int j = 0; j < q->h; j++) {
        int yy = y + j; if (yy < 0 || yy >= PANEL_H) continue;
        for (int i = 0; i < q->w; i++) {
            int xx = x + i; if (xx < 0 || xx >= PANEL_W) continue;
            uint32_t c = rgb_to_argb(q->rgb + ((size_t)j * q->w + i) * 3);
            if (mode == BL_INK) { if (c != C_BLACK && c != C_DARK) continue; }
            else if (mode == BL_LIT || (mode == BL_LITFACE && c != p->bg)) c = lit_colour(p, c);
            else if (mode == BL_DIM) c = dim_colour(p, c);
            p->out[yy * PANEL_W + xx] = c;
        }
    }
}
/* a button face of any size in the panel's style (the fallback when the skin is missing) */
static void p_button(panel_t *p, int x, int y, int w, int h, int lit) {
    uint32_t face = lit ? C_LIT2 : C_FACE, light = lit ? C_LIT : C_LIGHT;
    p_fill(p, x, y, w, h, C_BG);
    p_fill(p, x, y, w - 2, 1, C_DARK2); p_fill(p, x, y, 1, h - 2, C_DARK2);
    p_fill(p, x + 1, y + 1, w - 3, 1, C_BG); p_fill(p, x + 1, y + 1, 1, h - 3, C_BG);
    p_fill(p, x + 2, y + 2, w - 5, 2, light); p_fill(p, x + 2, y + 2, 2, h - 5, light);
    p_fill(p, x + 4, y + 4, w - 7, h - 7, face);
    p_fill(p, x + w - 3, y + 2, 1, h - 4, C_BG); p_fill(p, x + 2, y + h - 3, w - 4, 1, C_BG);
    p_fill(p, x + w - 1, y, 1, h, C_DARK); p_fill(p, x, y + h - 1, w, 1, C_DARK);
}
/* text in the Toaster's small capitals from the skin (ink only); letters the skin lacks are left out */
static int p_textw(const panel_t *p, const char *s) {
    int w = 0; char nm[16];
    for (; *s; s++) {
        if (*s == ' ') { w += 5; continue; }
        snprintf(nm, sizeof nm, "f_s_%c", toupper((unsigned char)*s));
        const piece_t *q = piece(p, nm); w += q ? q->w : 8;
    }
    return w;
}
static void p_text(panel_t *p, int x, int y, const char *s) {
    char nm[16];
    for (; *s; s++) {
        if (*s == ' ') { x += 5; continue; }
        snprintf(nm, sizeof nm, "f_s_%c", toupper((unsigned char)*s));
        const piece_t *q = piece(p, nm);
        if (q) { p_blit(p, q, x, y, BL_INK); x += q->w; } else x += 8;
    }
}
static void p_text_centred(panel_t *p, int x, int y, int w, const char *s) { p_text(p, x + (w - p_textw(p, s)) / 2, y, s); }

static void hit_add(panel_t *p, int x, int y, int w, int h, int kind, int arg) {
    if (p->nhits < 96) { panel_hit_t *h2 = &p->hits[p->nhits++]; h2->kind = kind; h2->arg = arg; h2->x = x; h2->y = y; h2->w = w; h2->h = h; }
}
const panel_hit_t *panel_hit(const panel_t *p, int x, int y) {
    for (int k = p->nhits - 1; k >= 0; k--) {             /* the last added wins: live controls over inactive areas */
        const panel_hit_t *h = &p->hits[k];
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) return h;
    }
    return NULL;
}
double panel_tbar_from_y(int gen, double y) {
    const desc_t *P = desc(gen);
    double t = (y - (P->tbar_y + P->tbar_h / 2)) / (double)P->tbar_travel;
    return t < 0 ? 0 : t > 1 ? 1 : t;
}
const char *panel_dead_name(int gen, int k) { const desc_t *P = desc(gen); return k >= 0 && k < P->ndead ? P->dead[k].name : ""; }
const char *panel_dead_what(int gen, int k) { const desc_t *P = desc(gen); return k >= 0 && k < P->ndead ? P->dead[k].what : ""; }
int panel_pages(int ncells) { int n = (ncells + 31) / 32; return n < 1 ? 1 : n > 9 ? 9 : n; }

/* The 2.0 keypad box: the skin picture holds the text of the screen it was cut from ("TRJ1 On", 011, clip 128), so the
   live values go over it in the Switcher's own faces (switcher_font.h): the name in its Switcher.font from (494, 265),
   the number in its digits from (492, 285) and the clip level from (412, 264), 16 apart. Grey levels on black. */
static void kp_fill(uint32_t *out, int x, int y, int w, int h) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) out[j * PANEL_W + i] = 0xFF000000u; }
static void kp_glyph(uint32_t *out, int x, int y, int w, int h, const char *const *rows, int x1) {
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        char lv = rows[j][i]; int px = x + i, py = y + j;
        if (lv == '0' || px < 0 || px >= x1 || py < 0 || py >= PANEL_H) continue;
        uint32_t g = (uint32_t)(lv - '0') * 85; out[py * PANEL_W + px] = 0xFF000000u | g << 16 | g << 8 | g;
    }
}
static void kp_digits(uint32_t *out, int x, int y, int n, int x1) {
    int d[3] = { n / 100 % 10, n / 10 % 10, n % 10 };
    for (int k = 0; k < 3; k++) kp_glyph(out, x + 16 * k, y, 16, 12, (const char *const *)swf_digit[d[k]], x1);
}
static void keypad20(uint32_t *out, const panel_state_t *st) {
    kp_fill(out, 488, 262, 184, 16); kp_fill(out, 488, 283, 53, 16);
    int x = 494;
    for (const unsigned char *s = (const unsigned char *)st->kp_name; *s; s++) {
        if (*s < SWF_LO || *s > SWF_HI) continue;
        const swf_glyph *gl = &swf_name[*s - SWF_LO];
        x += gl->kern; kp_glyph(out, x, 265, gl->width, SWF_H, gl->rows, 670); x += gl->space;
    }
    kp_digits(out, 492, 285, st->kp_num < 0 ? 0 : st->kp_num, 541);
    if (st->kp_clip >= 0) { kp_fill(out, 410, 262, 56, 16); kp_digits(out, 412, 264, st->kp_clip, 466); }
}

void panel_compose(panel_t *p, const panel_state_t *st, uint32_t *out) {
    char s[64], nm[24];
    const desc_t *P = desc(st->gen);
    int pages = panel_pages(st->ncells);
    p->out = out; p->nhits = 0;
    const piece_t *back = piece(p, "panel");
    if (back && back->w == PANEL_W && back->h == PANEL_H) p_blit(p, back, 0, 0, BL_OPAQUE);
    else {                                                /* no picture of the Switcher's screen: draw the frame of it */
        for (int i = 0; i < PANEL_W * PANEL_H; i++) out[i] = p->bg;
        for (int k = 0; k < P->ndead; k++) { const dead_t *d = &P->dead[k]; p_button(p, d->x, d->y, d->w, d->h, 0); if (d->w < 100) p_text_centred(p, d->x, d->y + (d->h - 12) / 2, d->w, d->name); }
        p_text_centred(p, 60, 450, 596, P->title);
    }
    /* effects grid */
    for (int k = 0; k < 32; k++) {
        int idx = st->page * 32 + k; int x = P->cell_x + P->cell_dx * (k % 8), y = P->cell_y + P->cell_dy * (k / 8);
        if (idx >= st->ncells) { p_fill(p, x, y, P->cell_w, P->cell_h, p->bg); continue; }
        const panel_cell_t *c = &st->cells[idx];
        snprintf(s, sizeof s, "cell_%s", c->cell); const piece_t *q = piece(p, s);
        if (q) p_blit(p, q, x, y, idx == st->sel ? BL_LIT : c->has_script ? BL_OPAQUE : BL_DIM);
        else {                                            /* no native picture: the module's icon in a drawn frame */
            p_button(p, x, y, P->cell_w, P->cell_h, idx == st->sel);
            if (c->has_icon && c->icon) for (int j = 0; j < 40; j++) for (int i = 0; i < 70; i++) {
                const unsigned char *r = c->icon + ((size_t)(j * 48 / 40) * 80 + (i * 80 / 70)) * 3;
                uint32_t col = 0xFF000000u | ((uint32_t)r[2] << 16) | ((uint32_t)r[1] << 8) | r[0];
                out[(y + 5 + j) * PANEL_W + x + 4 + i] = c->has_script ? col : dim_colour(p, col);
            }
        }
        hit_add(p, x, y, P->cell_w, P->cell_h, PH_CELL, k);
    }
    /* the inactive originals */
    for (int k = 0; k < P->ndead; k++) hit_add(p, P->dead[k].x, P->dead[k].y, P->dead[k].w, P->dead[k].h, PH_DEAD, k);
    { const piece_t *f = piece(p, st->frozen ? "freeze_lit" : "freeze");
      if (f) p_blit(p, f, P->frz_x, P->frz_y, BL_OPAQUE); else if (st->frozen) p_relight(p, P->frz_x, P->frz_y, P->frz_w, P->frz_h);
      hit_add(p, P->frz_x, P->frz_y, P->frz_w, P->frz_h, PH_FREEZE, 0);
      hit_add(p, P->load_x, P->load_y, P->load_w, P->load_h, PH_FSLOAD, 0);
      if (P->save_w) hit_add(p, P->save_x, P->save_y, P->save_w, P->save_h, PH_FSSAVE, 0); }
    /* tabs (a page beyond them, NT-Toaster's hidden page G, keeps the last tab lit) */
    int lit_tab = st->page >= P->ntabs ? P->ntabs - 1 : st->page;
    for (int k = 0; k < P->ntabs; k++) {
        int x = P->tab_x + P->tab_dx * k; snprintf(nm, sizeof nm, "tab_%c", 'A' + k); const piece_t *t = piece(p, nm);
        snprintf(nm, sizeof nm, "tab_%c_lit", 'A' + k); const piece_t *tl = piece(p, nm);
        if (t && k == lit_tab && tl) p_blit(p, tl, x, P->tab_y, BL_OPAQUE);
        else if (t) p_blit(p, t, x, P->tab_y, k == lit_tab ? BL_LIT : k < pages ? BL_OPAQUE : BL_DIM);
        else { p_button(p, x, P->tab_y, P->tab_w, P->tab_h, k == lit_tab); char b[2] = { (char)('A' + k), 0 }; p_text_centred(p, x, P->tab_y + 4, P->tab_w, b); }
        if (k < pages) hit_add(p, x, P->tab_y, P->tab_w, P->tab_h, PH_TAB, k);
    }
    /* the bus rows (Program, Preview, and on the 2.0 screen the Overlay row of the luminance key) */
    for (int row = 0; row < (P->buso_y ? 3 : 2); row++) {
        int y = row == 0 ? P->busp_y : row == 1 ? P->busv_y : P->buso_y, cur = row == 0 ? st->main_bus : row == 1 ? st->prev_bus : st->ovl_bus;
        for (int k = 0; k < 7; k++) {
            int src = k < 4 ? k + 1 : k == 4 ? PANEL_BUS_DV1 : k == 5 ? PANEL_BUS_DV2 : PANEL_BUS_BKG, x = k < 6 ? P->bus_x + P->bus_dx * k : P->bkg_x, lit = cur == src;
            if (k == 6 && !P->bkg_x) break;
            if (k < 4) snprintf(nm, sizeof nm, lit ? "bus_%d_lit" : "bus_%d", k + 1);
            else snprintf(nm, sizeof nm, lit ? "bus_%s_lit" : "bus_%s", k == 4 ? "DV1" : k == 5 ? "DV2" : "BKG");
            const piece_t *b = piece(p, nm);
            if (b) p_blit(p, b, x, y, BL_OPAQUE);
            else if (k == 4 || k == 5) { if (lit) p_relight(p, x, y, P->bus_w, P->bus_h); }   /* the background shows it unlit; light it in place */
            else {                                        /* older skin: a blank face and the digit as ink */
                b = piece(p, lit ? "btn48_lit" : "btn48"); if (b) p_blit(p, b, x, y, BL_OPAQUE); else p_button(p, x, y, P->bus_w, P->bus_h, lit);
                if (k < 4) { snprintf(nm, sizeof nm, "f_b_%d", k + 1); const piece_t *d = piece(p, nm); if (d) p_blit(p, d, x + (P->bus_w - d->w) / 2, y + (P->bus_h - d->h) / 2, BL_INK); }
                else p_text_centred(p, x, y + (P->bus_h - 12) / 2, P->bus_w, "BKG");
            }
            hit_add(p, x, y, P->bus_w, P->bus_h, row == 0 ? PH_BUSP : row == 1 ? PH_BUSV : PH_BUSO, src);
        }
    }
    if (P->key_w) {                                   /* the luminance key: the scissors light when keying (white scissors = key white), the clip box is live */
        if (st->key_mode) {
            p_relight(p, P->key_x, P->key_y, P->key_w, P->key_h);
            if (st->key_mode == 2) for (int j = P->key_y; j < P->key_y + P->key_h; j++) for (int i = P->key_x; i < P->key_x + P->key_w; i++)
                { uint32_t *q = &out[j * PANEL_W + i]; if (((*q >> 16) & 255) + ((*q >> 8) & 255) + (*q & 255) < 150) *q = 0xFFFFFFFFu; }
        }
        hit_add(p, P->key_x, P->key_y, P->key_w, P->key_h, PH_KEY, 0);
        hit_add(p, P->clip_x, P->clip_y, P->clip_w, P->clip_h, PH_CLIP, 0);
    }
    /* take, auto, speeds */
    { const piece_t *t = piece(p, "take"); if (t) p_blit(p, t, P->take_x, P->take_y, BL_OPAQUE); else { p_button(p, P->take_x, P->take_y, P->take_w, P->take_h, 0); p_text_centred(p, P->take_x, P->take_y + 5, P->take_w, "TAKE"); } hit_add(p, P->take_x, P->take_y, P->take_w, P->take_h, PH_TAKE, 0); }
    { const piece_t *a = piece(p, st->running ? "auto_lit" : "auto"); if (a) p_blit(p, a, P->auto_x, P->auto_y, BL_OPAQUE); else { p_button(p, P->auto_x, P->auto_y, P->auto_w, P->auto_h, st->running); p_text_centred(p, P->auto_x, P->auto_y + 5, P->auto_w, "AUTO"); } hit_add(p, P->auto_x, P->auto_y, P->auto_w, P->auto_h, PH_AUTO, 0); }
    for (int k = 0; k < 3; k++) {
        int x = P->spd_x + P->spd_dx * k, lit = st->speed == "SMF"[k];
        snprintf(nm, sizeof nm, lit ? "spd_%c_lit" : "spd_%c", "SMF"[k]); const piece_t *b = piece(p, nm);
        if (b) p_blit(p, b, x, P->spd_y, BL_OPAQUE);
        else {
            b = piece(p, lit ? "spd_lit" : "spd"); if (b) p_blit(p, b, x, P->spd_y, BL_OPAQUE); else p_button(p, x, P->spd_y, P->spd_w, P->spd_h, lit);
            char ch[2] = { "SMF"[k], 0 }; p_text_centred(p, x, P->spd_y + 5, P->spd_w, ch);
        }
        hit_add(p, x, P->spd_y, P->spd_w, P->spd_h, PH_SPD, k);
    }
    /* the T-bar: the slot runs the whole way, the handle rides over it */
    { const piece_t *slot = piece(p, "tbar_slot"), *hd = piece(p, "tbar_handle");
      double pos = st->tbar < 0 ? 0 : st->tbar > 1 ? 1 : st->tbar; int hy = P->tbar_y + (int)(pos * P->tbar_travel);
      int top = P->slot_y < P->tbar_y ? P->slot_y : P->tbar_y, bottom = P->slot_y + P->slot_h > P->tbar_y + P->tbar_travel + P->tbar_h ? P->slot_y + P->slot_h : P->tbar_y + P->tbar_travel + P->tbar_h;
      p_fill(p, P->tbar_x, top, P->tbar_w, bottom - top, p->bg);
      if (slot) p_blit(p, slot, P->slot_x, P->slot_y, BL_OPAQUE); else p_fill(p, P->slot_x + 5, P->slot_y, 6, P->slot_h, C_DARK);
      if (hd) p_blit(p, hd, P->tbar_x, hy, (P->tbar_lit && (st->dragging || st->running)) ? BL_LITFACE : BL_OPAQUE); else p_button(p, P->tbar_x, hy, P->tbar_w, P->tbar_h, st->dragging);
      hit_add(p, P->tbar_x, top, P->tbar_w, bottom - top, PH_TBAR, 0); }
    if (st->gen == 0 && st->kp_name) keypad20(out, st);
    p->out = NULL;
}

void panel_resample_tv(const uint32_t *in, uint32_t *out) {
    for (int j = 0; j < PANEL_TV_H; j++) {
        double sy = (j + 0.5) * PANEL_H / (double)PANEL_TV_H - 0.5; if (sy < 0) sy = 0;
        int y0 = (int)sy; if (y0 > PANEL_H - 1) y0 = PANEL_H - 1;
        int y1 = y0 + 1 < PANEL_H ? y0 + 1 : y0, f = (int)((sy - y0) * 256 + 0.5);
        const uint32_t *a = in + (size_t)y0 * PANEL_W, *b = in + (size_t)y1 * PANEL_W; uint32_t *o = out + (size_t)j * PANEL_W;
        if (f == 0 || y0 == y1) { memcpy(o, a, PANEL_W * 4); continue; }
        for (int i = 0; i < PANEL_W; i++) {
            uint32_t p = a[i], q = b[i];
            uint32_t r = (((p >> 16) & 255) * (256 - f) + ((q >> 16) & 255) * f) >> 8, g = (((p >> 8) & 255) * (256 - f) + ((q >> 8) & 255) * f) >> 8, bl = ((p & 255) * (256 - f) + (q & 255) * f) >> 8;
            o[i] = 0xFF000000u | (r << 16) | (g << 8) | bl;
        }
    }
}
