/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster on the web: the switcher engine behind the page.
 *
 * The same card model, effect player and panel as the Windows shell (libtoastercard, shell/panel.c), with the
 * shell's switcher logic re-expressed here without a window system: the idle header burst, AUTO, TAKE, the
 * T-bar, FREEZE, the speed fallback, the banks saved around a transition, holding effects, and the sound
 * shares that follow Program. Everything the page does goes through the flat `we_*` calls below; the
 * JavaScript shell (web/site/app.js) owns the canvases, the <video> inputs, the sound and the fetches.
 *
 * Original card and the Toaster 2.0 effects only (the web decisions of 2026-11-19). The effect scripts
 * arrive one at a time as the page fetches them: the engine says which script it wants (we_need), the page
 * hands the packed bytes over (we_script_loaded), and the engine unpacks them (LZMA, with the body raw
 * inside the FXS2 container) and plays them.
 *
 * Built by web/build.py with Emscripten; web/test/ref.c builds the same file natively as the reference
 * for the pixel check.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include "../../libtoastercard/tc_fx.h"
#include "../../libtoastercard/tc_fsfile.h"
#include "../../shell/panel.h"
#include "../../libtoastercard/lzma/LzmaDec.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#define WE_API EMSCRIPTEN_KEEPALIVE
#else
#define WE_API
#endif

#define PW TC_PICTURE_W
#define PH TC_PICTURE_H
#define NPIX ((size_t)PW * PH)
#define BUS_DV1 5
#define BUS_DV2 6
#define BUS_BKG 7
#define MAXCELLS 288

/* the panel as the page shows it: the TV-aspect screen (716x569) cropped to its content */
#define CROP_X 30
#define CROP_Y 30
#define CROP_W 662
#define CROP_H 510

/* ------------------------------------------------------------------ state */
typedef struct { char cell[5], label[25], file[25]; unsigned char icon[80 * 48 * 3]; int has_icon, has_script; int speeds; char defspeed; int fields[3]; } cell_t;
static cell_t g_cells[MAXCELLS];
static int g_ncells = 0;
static panel_cell_t g_pcells[MAXCELLS];

static tc_card *g_card;
static panel_t *g_panel;
static tc_rgba g_inpic[4][NPIX];
static uint32_t g_pbits[PANEL_W * PANEL_H], g_tvbits[PANEL_W * PANEL_TV_H];
static uint8_t g_panel_rgba[CROP_W * CROP_H * 4];
static unsigned g_version = 1, g_composed_version = 0;   /* the panel state changes; what the last compose showed */

static int g_main = 1, g_prev = 2;
static int g_burst = 4;
static int g_page = 0, g_sel = -1;
static char g_speed = 'M';
static tc_fx *g_fx; static int g_fxpos = -1;
static tc_fx *g_tfx; static int g_tfx_shared = 0;        /* g_tfx is g_fx (the selected speed is S) */
static int g_tcur = -1;
static double g_tbar = 0;
static int g_dragging = 0;
static tc_fx *g_run; static int g_run_first = 0;
typedef struct { int start, period, end; } hold_t;
static hold_t g_hold; static int g_holding = 0, g_release = 0;
static unsigned g_fields = 0, g_frames = 0;
static float g_gain[4];
static double g_progress = 0;
static int g_frozen = 0, g_unfreeze_to = 1;
static tc_framestore *g_banks_kept; static int g_banks_kept_valid = 0;
static int g_auto_pending = 0;                              /* AUTO pressed while the script was still on its way */
static char g_status[320] = "";
static char g_fsname[2][80] = { "", "" };

/* the scripts the page should fetch: slot 0 runs AUTO at the chosen speed, slot 1 is the T-bar's slow recording */
typedef struct { int cell; char speed; int loaded; } want_t;
static want_t g_want[2] = { { -1, 0, 0 }, { -1, 0, 0 } };

static void status(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(g_status, sizeof g_status - 1, fmt, ap); va_end(ap); g_status[sizeof g_status - 1] = 0; }
static void changed(void) { g_version++; }

/* ------------------------------------------------------------------ the grid */
/* 'NTG1' u16 count | cell[4] label[20] file[20] icon[3840] (2.0: four-colour icons)
   'NTG2' u16 count | cell[4] label[24] file[24] u8 has_icon icon[11520] (RGB icons) */
WE_API int we_load_grid(const unsigned char *data, size_t len) {
    g_ncells = 0; memset(g_cells, 0, sizeof g_cells);
    if (len < 6 || (memcmp(data, "NTG1", 4) && memcmp(data, "NTG2", 4))) return 0;
    int v2 = data[3] == '2', n = data[4] | (data[5] << 8); size_t at = 6;
    for (int k = 0; k < n && k < MAXCELLS; k++) {
        cell_t *c = &g_cells[k];
        if (v2) {
            if (at + 53 + 11520 > len) break;
            const unsigned char *rec = data + at, *raw = data + at + 53; at += 53 + 11520;
            memcpy(c->cell, rec, 4); memcpy(c->label, rec + 4, 24); memcpy(c->file, rec + 28, 24); c->has_icon = rec[52];
            memcpy(c->icon, raw, 11520);
        } else {
            static const unsigned char grey[4] = { 0, 96, 170, 255 };
            if (at + 44 + 3840 > len) break;
            const unsigned char *rec = data + at, *raw = data + at + 44; at += 44 + 3840;
            memcpy(c->cell, rec, 4); memcpy(c->label, rec + 4, 20); memcpy(c->file, rec + 24, 20); c->has_icon = 1;
            for (int i = 0; i < 3840; i++) c->icon[3 * i] = c->icon[3 * i + 1] = c->icon[3 * i + 2] = grey[raw[i] & 3];
        }
        c->defspeed = 'M';
        g_ncells = k + 1;
    }
    for (int k = 0; k < g_ncells; k++) { memcpy(g_pcells[k].cell, g_cells[k].cell, 5); g_pcells[k].has_icon = g_cells[k].has_icon; g_pcells[k].icon = g_cells[k].icon; }
    changed();
    return g_ncells;
}
WE_API int we_cell_count(void) { return g_ncells; }
WE_API const char *we_cell_code(int k) { return k >= 0 && k < g_ncells ? g_cells[k].cell : ""; }
WE_API const char *we_cell_label(int k) { return k >= 0 && k < g_ncells ? g_cells[k].label : ""; }
WE_API int we_cell_index(const char *code) { for (int k = 0; k < g_ncells; k++) if (!strcmp(g_cells[k].cell, code)) return k; return -1; }
/* What the server has for a cell (from the manifest): bit 0 S, bit 1 M, bit 2 F; the effect's own default speed
   ('S', 'M' or 'F', as the Switcher reports it when the effect is chosen); the run fields at each speed (0 unknown). */
WE_API void we_set_cell_info(int k, int speeds, int defspeed, int fs, int fm, int ff) {
    if (k < 0 || k >= g_ncells) return;
    g_cells[k].speeds = speeds & 7; g_cells[k].has_script = speeds != 0;
    g_cells[k].defspeed = defspeed == 'S' || defspeed == 'F' ? (char)defspeed : 'M';
    g_cells[k].fields[0] = fs; g_cells[k].fields[1] = fm; g_cells[k].fields[2] = ff;
    g_pcells[k].has_script = g_cells[k].has_script;
    changed();
}
static int speed_bit(char s) { return s == 'S' ? 1 : s == 'M' ? 2 : s == 'F' ? 4 : 0; }
/* The speed to play for a cell at the wanted speed: the wanted one, or the nearest recorded one, or 0. */
static char script_for(int k, char want) {
    const char *order = want == 'S' ? "SMF" : want == 'M' ? "MSF" : "FMS";
    for (int i = 0; i < 3; i++) if (g_cells[k].speeds & speed_bit(order[i])) return order[i];
    return 0;
}

/* ------------------------------------------------------------------ the engine (as shell/nt-toaster.c) */
static hold_t hold_of(const tc_fx *fx) {
    hold_t h = { 0, 0, 0 };
    if (!fx) return h;
    const char *m = tc_fx_meta(fx);
    const char *p;
    p = strstr(m, "\"hold_period\""); if (p) { p += 13; while (*p == ' ' || *p == ':' || *p == '"') p++; h.period = atoi(p); }
    p = strstr(m, "\"hold_start\"");  if (p) { p += 12; while (*p == ' ' || *p == ':' || *p == '"') p++; h.start = atoi(p); }
    p = strstr(m, "\"hold_end\"");    if (p) { p += 10; while (*p == ' ' || *p == ':' || *p == '"') p++; h.end = atoi(p); }
    if (h.period <= 0 || h.start < 0 || h.end <= h.start || h.end > tc_fx_fields(fx)) h.period = 0;
    return h;
}

/* One idle field as the Switcher 2.0 sends it, optionally with the six-line header burst (plain cut:
   CDS = Cd, Program = Main source, Preview = Preview source) and address headers on the other picture lines. */
static int idle_field(int with_burst) {
    static tc_rgba line[TC_LINE_PIXELS];
    tc_rgba bg = tc_rgba_make(0x77, 0x77, 0x66);
    for (int p = 0; p < TC_LINE_PIXELS; p++) line[p] = bg;
    int am = g_main - 1, pv = g_prev - 1, lk = 4, fill = am, lka = 128;
    tc_header burst[6] = {
        { 0x8F00, 0x7400, 0x0000, 0x0F00 }, { 0x9F00, 0xFF00, 0x1700, 0x0F00 },
        { (uint16_t)(0xA000 | (am << 8)), 0xF000, (uint16_t)(0x2000 | (fill << 8)), 0x0F00 },
        { (uint16_t)(0x4800 | (lk << 8)), (uint16_t)(0xF000 | (pv << 8)), 0x3800, 0x0F00 },
        { (uint16_t)(0xB000 | ((lka & 15) << 8)), (uint16_t)(0xF000 | ((lka >> 4) << 8)), 0x4800, 0x0F00 }, { 0x8F00, 0x7500, 0x5100, 0x0F00 } };
    for (int vpos = 20; vpos < 305; vpos++) {
        int row = vpos - 21;
        tc_header h = { 0, 0, 0, 0 };
        if (row >= 0 && row < 241) {
            if (with_burst && row < 6) h = burst[row];
            else { h.r = 0xF000; h.g = 0x7000; h.b = (uint16_t)((row & 15) << 12); h.i = (uint16_t)((row >> 4) << 12); }
        }
        tc_card_line(g_card, vpos, h, line);
    }
    return tc_card_end_field(g_card);
}
static void request_cut(void) { g_burst = 4; }

static void banks_save(void) {
    if (!g_banks_kept) g_banks_kept = (tc_framestore *)malloc(sizeof *g_banks_kept);
    if (!g_banks_kept) return;
    memcpy(g_banks_kept, tc_card_banks(g_card), sizeof *g_banks_kept); g_banks_kept_valid = 1;
}
static void banks_restore(void) {
    if (!g_banks_kept_valid) return;
    memcpy(tc_card_banks(g_card), g_banks_kept, sizeof *g_banks_kept);
}
static int back_to_program(void) {
    int done = 0;
    banks_restore();
    request_cut();
    for (int k = 0; k < 2; k++) done |= idle_field(1) == 1;
    g_burst = 2;
    return done;
}
static int busy(void) { return g_fxpos >= 0 || g_tcur >= 0; }

static void free_scripts(void) {
    if (g_tfx && !g_tfx_shared) tc_fx_free(g_tfx);
    g_tfx = NULL; g_tfx_shared = 0;
    if (g_fx) tc_fx_free(g_fx);
    g_fx = NULL;
}
static void say_selected(void) {
    if (g_sel < 0) { status("No effect selected. TAKE cuts; tap a crouton to pick an effect."); return; }
    const cell_t *c = &g_cells[g_sel];
    if (!c->has_script) { status("%s  %s: not captured yet", c->cell, c->label); return; }
    char sp = g_want[0].speed;
    if (!g_fx) { status("%s  %s   speed %c   loading...", c->cell, c->label, g_speed); return; }
    int run = tc_fx_fields(g_fx) - tc_fx_select_fields(g_fx);
    hold_t h = hold_of(g_fx);
    status("%s  %s   speed %c%s   %d fields (%.1f s)%s", c->cell, c->label, g_speed,
           sp == g_speed ? "" : sp == 'S' ? " (playing the slow recording)" : sp == 'M' ? " (playing the medium recording)" : " (playing the fast recording)",
           run, run / 59.94, h.period ? "   holds until AUTO again" : "");
}
/* The selected cell at the chosen speed: say which scripts the page should fetch. */
static void load_selected(void) {
    free_scripts();
    g_want[0].cell = g_want[1].cell = -1; g_want[0].loaded = g_want[1].loaded = 0; g_want[0].speed = g_want[1].speed = 0;
    g_auto_pending = 0;
    if (g_sel < 0) { say_selected(); return; }
    const cell_t *c = &g_cells[g_sel];
    char sp = script_for(g_sel, g_speed);
    if (!sp) { say_selected(); return; }
    g_want[0].cell = g_sel; g_want[0].speed = sp;
    if (c->speeds & 1) { g_want[1].cell = g_sel; g_want[1].speed = 'S'; }
    say_selected();
}
WE_API void we_select_cell(int idx) {
    if (busy()) return;
    if (idx >= g_ncells) idx = -1;
    g_sel = idx;
    if (idx >= 0) g_speed = g_cells[idx].defspeed;       /* selecting an effect resets the speed to its own default, as the Switcher does */
    load_selected(); changed();
}
WE_API void we_set_page(int p) {
    int pages = panel_pages(g_ncells);
    if (p < 0) p = 0; if (p >= pages) p = pages - 1;
    g_page = p; changed();
}
static void swap_buses(void) { int t = g_main; g_main = g_prev; g_prev = t; request_cut(); changed(); }
static void after_effect(void) {
    int am = (int)tc_am(tc_card_regs(g_card));
    banks_restore(); g_banks_kept_valid = 0;
    if (am == g_main - 1) request_cut(); else swap_buses();
    g_tbar = 0; changed();
}
WE_API void we_take(void) { if (busy()) return; swap_buses(); }
static void start_auto(void) {
    banks_save();
    g_run = g_fx; g_run_first = tc_fx_select_fields(g_fx); g_fxpos = g_run_first; g_hold = hold_of(g_fx); g_holding = 0; g_release = 0;
    changed();
}
WE_API void we_auto(void) {
    if (g_fxpos >= 0) { if (g_holding) g_release = 1; return; }       /* AUTO again takes a holding effect off */
    if (g_tcur >= 0 && g_tfx) {                                       /* the bar is part-way: finish from where it stands */
        g_run = g_tfx; g_run_first = tc_fx_select_fields(g_tfx); g_fxpos = g_tcur + 1; g_tcur = -1; g_dragging = 0; g_hold.period = 0; changed(); return;
    }
    if (g_sel >= 0 && g_want[0].cell >= 0 && !g_fx) { g_auto_pending = 1; return; }   /* the script is still on its way: run it when it lands */
    if (!g_fx) { we_take(); return; }
    start_auto();
}
WE_API void we_set_bus(int which, int source) {
    if (busy() || source < 1 || source > 7) return;
    if (which == 0) g_main = source; else g_prev = source;
    if (which == 0 && g_frozen && source != BUS_DV1) g_frozen = 0;
    request_cut(); changed();
}
WE_API void we_set_speed(int s) {
    if (busy() || (s != 'S' && s != 'M' && s != 'F')) return;
    g_speed = (char)s; load_selected(); changed();
}
WE_API void we_freeze(void) {
    if (busy()) return;
    if (g_frozen && g_main == BUS_DV1) { g_frozen = 0; we_set_bus(0, g_unfreeze_to); status("FREEZE off: Program back on %s", g_unfreeze_to == BUS_BKG ? "the background" : g_unfreeze_to == BUS_DV2 ? "DV2" : "an input"); return; }
    tc_fs_grab(tc_card_banks(g_card), 0, tc_card_program(g_card));
    g_unfreeze_to = g_main; strcpy(g_fsname[0], "(frozen Program)");
    we_set_bus(0, BUS_DV1); g_frozen = 1;
    status("FREEZE: Program grabbed into DV1 and put on Program. FREEZE again puts the old source back.");
    changed();
}
/* The T-bar: the page reports the pointer in panel rows (716x484 space). */
WE_API void we_tbar_down(double y) {
    if (g_fxpos >= 0) return;
    g_dragging = 1; g_tbar = panel_tbar_from_y(0, y); changed();
}
WE_API void we_tbar_move(double y) { if (!g_dragging) return; g_tbar = panel_tbar_from_y(0, y); changed(); }
WE_API void we_tbar_up(void) { if (!g_dragging) return; g_dragging = 0; changed(); }

/* Load a Toaster framestore file (either on-disk form) into bank 0 (DV1) or 1 (DV2). Returns 0 or tc_fsfile's error. */
WE_API int we_fs_load(int bank, const unsigned char *data, size_t len, const char *name) {
    if (bank < 0 || bank > 1) return -1;
    tc_fsfile_info info; int r = tc_fsfile_parse(data, len, tc_card_banks(g_card), bank, &info);
    if (r) { status("DV%d: %s", bank + 1, r == -2 ? "not an IFF framestore" : r == -3 ? "not a Toaster framestore geometry" : "bad or short picture data"); return r; }
    snprintf(g_fsname[bank], sizeof g_fsname[bank], "%s", name ? name : "framestore");
    if (bank == 0) g_frozen = 0;
    status("DV%d: %s  (%s%s)", bank + 1, g_fsname[bank], tc_fsfile_form_name(info.form), info.compressed ? ", packed" : "");
    request_cut(); changed();
    return 0;
}
WE_API const char *we_fs_name(int bank) { return bank >= 0 && bank < 2 ? g_fsname[bank] : ""; }
/* A bank's picture as RGBA (752x480), for a tile of what DV1 / DV2 hold. */
static tc_rgba g_bankpic[NPIX];
WE_API const tc_rgba *we_bank_picture(int bank) { tc_fs_picture(tc_card_banks(g_card), bank & 1, PH, g_bankpic); return g_bankpic; }

/* Decode a framestore file to a picture without touching the banks (an input showing a framestore as a still).
   Returns 752x480 RGBA, or NULL when the file is not a framestore. */
WE_API const tc_rgba *we_fs_decode(const unsigned char *data, size_t len) {
    static tc_framestore *fs;
    if (!fs) fs = (tc_framestore *)calloc(1, sizeof *fs);
    if (!fs || tc_fsfile_parse(data, len, fs, 0, NULL)) return NULL;
    tc_fs_picture(fs, 0, PH, g_bankpic);
    return g_bankpic;
}

/* T-bar: field of the scrub script for a bar position. */
static int tbar_field(double t) {
    int a = tc_fx_select_fields(g_tfx), b = tc_fx_fields(g_tfx) - 1;
    int k = a + (int)(t * (b - a) + 0.5);
    return k < a ? a : k > b ? b : k;
}

/* Run one field of the engine; returns 1 when a frame was composed (then we_program / we_preview are new). */
WE_API int we_field(void) {
    int done = 0; double progress = 0;
    if (g_fxpos >= 0 && g_run) {
        int n = tc_fx_fields(g_run);
        if (g_hold.period) {
            if (g_fxpos == g_hold.start + g_hold.period) {
                g_holding = 1;
                if (g_release && ((g_hold.end - g_hold.start) % g_hold.period) == 0) { g_fxpos = g_hold.end; g_holding = 0; g_hold.period = 0; }
                else g_fxpos = g_hold.start;
            } else if (g_holding && g_release && g_fxpos == g_hold.start + (g_hold.end - g_hold.start) % g_hold.period) {
                g_fxpos = g_hold.end; g_holding = 0; g_hold.period = 0;
            }
        }
        done = tc_fx_play_field(g_run, g_fxpos++, g_card, g_main, g_prev) == 1;
        progress = g_hold.period ? 0.0 : (double)(g_fxpos - g_run_first) / (double)(n - g_run_first > 0 ? n - g_run_first : 1);
        if (g_fxpos >= n) { g_fxpos = -1; g_run = NULL; g_holding = 0; after_effect(); progress = 0; }
        if (!g_dragging) { g_tbar = g_fxpos >= 0 ? progress : 0; changed(); }     /* the handle rides along while AUTO runs */
    } else if (g_tfx && (g_dragging || g_tcur >= 0)) {
        int a = tc_fx_select_fields(g_tfx), last = tc_fx_fields(g_tfx) - 1;
        int target = tbar_field(g_tbar);
        if (!g_dragging && g_tbar >= 0.999) {
            for (int k = g_tcur + 1; k <= last; k++) done |= tc_fx_play_field(g_tfx, k, g_card, g_main, g_prev) == 1;
            g_tcur = -1; after_effect();
        } else if (!g_dragging && g_tbar <= 0.001) {
            g_tcur = -1; done = back_to_program(); g_banks_kept_valid = 0; changed();
        } else {
            if (g_tcur < 0) { banks_save(); g_tcur = a - 1; }
            if (target < g_tcur) { back_to_program(); g_tcur = a - 1; }
            if (target > g_tcur) { for (int k = g_tcur + 1; k <= target; k++) done |= tc_fx_play_field(g_tfx, k, g_card, g_main, g_prev) == 1; g_tcur = target; }
            else done = tc_fx_play_field(g_tfx, g_tcur < a ? a : g_tcur, g_card, g_main, g_prev) == 1;
            progress = g_tbar;
        }
    } else {
        done = idle_field(g_burst > 0) == 1;
        if (g_burst > 0) g_burst--;
    }
    for (int n = 0; n < 4; n++) g_gain[n] = 0;
    if (g_main <= 4) g_gain[g_main - 1] += (float)(1.0 - progress);
    if (g_prev <= 4) g_gain[g_prev - 1] += (float)progress;
    g_progress = progress;
    g_fields++;
    if (done) g_frames++;
    return done;
}

/* ------------------------------------------------------------------ scripts in and out */
/* Which script the page should fetch for slot 0 (AUTO) or 1 (the T-bar): cell index * 4 + speed (0 S, 1 M, 2 F),
   or -1 when nothing is wanted or it has arrived. */
WE_API int we_need(int slot) {
    if (slot < 0 || slot > 1) return -1;
    const want_t *w = &g_want[slot];
    if (w->cell < 0 || w->loaded) return -1;
    return w->cell * 4 + (w->speed == 'S' ? 0 : w->speed == 'M' ? 1 : 2);
}
static void *lz_alloc(ISzAllocPtr p, size_t size) { (void)p; return malloc(size); }
static void lz_free(ISzAllocPtr p, void *a) { (void)p; free(a); }
static const ISzAlloc g_lzalloc = { lz_alloc, lz_free };
/* A packed script: u32 raw length | the .lzma stream (5 property bytes, 8 size bytes, data). Returns the unpacked bytes. */
static uint8_t *unpack(const uint8_t *data, size_t len, size_t *outlen) {
    if (len < 4 + LZMA_PROPS_SIZE + 8) return NULL;
    size_t raw = (size_t)data[0] | ((size_t)data[1] << 8) | ((size_t)data[2] << 16) | ((size_t)data[3] << 24);
    uint8_t *out = (uint8_t *)malloc(raw ? raw : 1);
    if (!out) return NULL;
    SizeT dst = raw, src = len - 4 - LZMA_PROPS_SIZE - 8; ELzmaStatus st;
    SRes r = LzmaDecode(out, &dst, data + 4 + LZMA_PROPS_SIZE + 8, &src, data + 4, LZMA_PROPS_SIZE, LZMA_FINISH_ANY, &st, &g_lzalloc);
    if (r != SZ_OK || dst != raw) { free(out); return NULL; }
    *outlen = dst;
    return out;
}
/* The page hands a fetched script over. Returns 1 if the engine took it, 0 if it no longer wants it or it is bad. */
WE_API int we_script_loaded(int cell, int speed, const uint8_t *data, size_t len) {
    int took = 0;
    for (int slot = 0; slot < 2; slot++) {
        want_t *w = &g_want[slot];
        if (w->cell != cell || w->speed != speed || w->loaded) continue;
        tc_fx *fx = NULL;
        if (slot == 1 && g_want[0].cell == cell && g_want[0].speed == speed && g_fx) { fx = g_fx; g_tfx_shared = 1; }
        else {
            size_t n = 0; uint8_t *raw = unpack(data, len, &n);
            if (!raw) { status("%s: cannot unpack the %c recording", g_cells[cell].cell, speed); return 0; }
            fx = tc_fx_load_mem(raw, n); free(raw);
            if (!fx) { status("%s: bad %c recording", g_cells[cell].cell, speed); return 0; }
        }
        if (slot == 0) { g_fx = fx; if (g_want[1].cell == cell && g_want[1].speed == speed && !g_want[1].loaded) { g_tfx = fx; g_tfx_shared = 1; g_want[1].loaded = 1; } }
        else g_tfx = fx;
        w->loaded = 1; took = 1;
    }
    if (took) { say_selected(); changed(); }
    if (g_auto_pending && g_fx && !busy()) { g_auto_pending = 0; start_auto(); }
    return took;
}
/* A script that the server does not have after all: forget the want (the status says so). */
WE_API void we_script_missing(int cell, int speed) {
    for (int slot = 0; slot < 2; slot++) if (g_want[slot].cell == cell && g_want[slot].speed == speed) { g_want[slot].cell = -1; }
    if (cell >= 0 && cell < g_ncells) status("%s  %s: the %c recording could not be fetched", g_cells[cell].cell, g_cells[cell].label, speed);
    g_auto_pending = 0; changed();
}

/* ------------------------------------------------------------------ the panel */
WE_API int we_load_skin(const unsigned char *data, size_t len) { int n = panel_load_skin_mem(g_panel, data, len); changed(); return n; }
static void compose(void) {
    panel_state_t st; memset(&st, 0, sizeof st);
    st.gen = 0; st.page = g_page; st.sel = g_sel; st.ncells = g_ncells; st.cells = g_pcells;
    st.main_bus = g_main; st.prev_bus = g_prev; st.ovl_bus = 0; st.key_mode = 0;
    st.speed = g_speed; st.running = g_fxpos >= 0; st.dragging = g_dragging; st.frozen = g_frozen;
    st.tbar = g_fxpos >= 0 ? g_tbar : (g_dragging || g_tcur >= 0) ? g_tbar : 0;
    st.kp_name = g_sel >= 0 && g_sel < g_ncells ? g_cells[g_sel].label : ""; st.kp_num = g_sel >= 0 ? g_sel % 32 + 1 : 0; st.kp_clip = -1;   /* the clip box: no keying here */
    panel_compose(g_panel, &st, g_pbits);
    g_composed_version = g_version;
}
WE_API int we_panel_dirty(void) { return g_composed_version != g_version; }
/* The screen for the page: the TV-aspect panel cropped to its content, CROP_W x CROP_H RGBA bytes. */
WE_API const uint8_t *we_panel(void) {
    if (we_panel_dirty()) compose();
    panel_resample_tv(g_pbits, g_tvbits);
    uint8_t *o = g_panel_rgba;
    for (int j = 0; j < CROP_H; j++) {
        const uint32_t *row = g_tvbits + (size_t)(j + CROP_Y) * PANEL_W + CROP_X;
        for (int i = 0; i < CROP_W; i++) { uint32_t c = row[i]; *o++ = (uint8_t)(c >> 16); *o++ = (uint8_t)(c >> 8); *o++ = (uint8_t)c; *o++ = 255; }
    }
    return g_panel_rgba;
}
WE_API int we_panel_w(void) { return CROP_W; }
WE_API int we_panel_h(void) { return CROP_H; }
/* The whole screen, PANEL_W x PANEL_H 0xAARRGGBB as panel.c composes it (the reference test looks at it). */
WE_API const uint32_t *we_panel_raw(void) { if (we_panel_dirty()) compose(); return g_pbits; }

/* What a point of the panel (716x484 coordinates) is for the page: the control under it, or, for a dead pixel, the
   nearest live control; the tabs own the columns under them (the name and number boxes), the T-bar has a wide grab
   zone. Returns kind | arg << 8 (panel.h's PH_* kinds), 0 for nothing. */
static int live_kind(int kind) {
    return kind == PH_CELL || kind == PH_TAB || kind == PH_BUSP || kind == PH_BUSV || kind == PH_TAKE || kind == PH_AUTO || kind == PH_SPD || kind == PH_TBAR || kind == PH_FREEZE;
}
WE_API int we_hit(int x, int y) {
    if (we_panel_dirty()) compose();
    const panel_hit_t *h = panel_hit(g_panel, x, y);
    if (h && live_kind(h->kind)) return h->kind | (h->arg << 8);
    /* The original Switcher's buttons this version leaves inactive (PROJECT, TOASTERPAINT, CHROMAFX, CG, 3D, the Overlay
       row, the scissors and clip, the framestore load and save icons) do nothing: only real gaps go to the nearest control.
       The effect name box and the direction arrow under the tabs (dead 5 and 6 of the 2.0 screen) are not buttons: the tabs
       own them, as the nearest-control rule gives them. */
    if (h && h->kind == PH_DEAD && h->arg == 0) return PH_DEAD;        /* PROJECT, the disk with the "?": the page opens its help */
    if (h && !(h->kind == PH_DEAD && (h->arg == 5 || h->arg == 6))) return 0;
    const panel_hit_t *hits; int n = panel_hits(g_panel, &hits);
    double best = 1e18; int found = 0;
    for (int k = 0; k < n; k++) {
        const panel_hit_t *r = &hits[k];
        if (!live_kind(r->kind)) continue;
        int x0 = r->x, y0 = r->y, x1 = r->x + r->w, y1 = r->y + r->h;
        if (r->kind == PH_TAB) y1 = r->arg >= 2 && r->arg <= 4 ? 350 : 300;     /* the tabs own the boxes under them */
        if (r->kind == PH_TBAR) { x0 -= 20; x1 += 20; }
        double dx = x < x0 ? x0 - x : x >= x1 ? x - x1 + 1 : 0, dy = y < y0 ? y0 - y : y >= y1 ? y - y1 + 1 : 0;
        double d = dx * dx + dy * dy;
        if (d < best) { best = d; found = r->kind | (r->arg << 8); }
    }
    return found;
}
/* What is exactly at a point, inactive controls included (for the tips): kind | arg << 8, 0 for nothing. */
WE_API int we_hit_raw(int x, int y) {
    if (we_panel_dirty()) compose();
    const panel_hit_t *h = panel_hit(g_panel, x, y);
    return h ? h->kind | (h->arg << 8) : 0;
}
/* A tap at a point: do what the control does. Returns the kind hit (so the page can start a T-bar drag on PH_TBAR). */
WE_API int we_tap(int x, int y) {
    int h = we_hit(x, y), kind = h & 255, arg = h >> 8;
    switch (kind) {
    case PH_CELL: { int idx = g_page * 32 + arg; if (idx >= g_ncells) break;
                    if (idx == g_sel && (g_fx || g_auto_pending || busy())) we_auto(); else we_select_cell(idx); break; }
    case PH_TAB: we_set_page(arg); break;
    case PH_BUSP: we_set_bus(0, arg); break;
    case PH_BUSV: we_set_bus(1, arg); break;
    case PH_TAKE: we_take(); break;
    case PH_AUTO: we_auto(); break;
    case PH_SPD: we_set_speed("SMF"[arg]); break;
    case PH_FREEZE: we_freeze(); break;
    default: break;
    }
    return kind;
}

/* ------------------------------------------------------------------ what the page shows */
WE_API const tc_rgba *we_input(int n) { return g_inpic[n & 3]; }
WE_API const tc_rgba *we_program(void) { return tc_card_program(g_card); }
WE_API const tc_rgba *we_preview(void) { return tc_card_preview(g_card); }
WE_API float we_gain(int n) { return n >= 0 && n < 4 ? g_gain[n] : 0; }
WE_API const char *we_status(void) { return g_status; }
enum { WG_MAIN, WG_PREV, WG_PAGE, WG_SEL, WG_SPEED, WG_RUNNING, WG_FROZEN, WG_HOLDING, WG_LOADING, WG_FIELDS, WG_FRAMES, WG_PAGES, WG_TBAR_MILLI, WG_DRAGGING, WG_BUSY, WG_PROGRESS_MILLI };
WE_API int we_get(int what) {
    switch (what) {
    case WG_MAIN: return g_main; case WG_PREV: return g_prev; case WG_PAGE: return g_page; case WG_SEL: return g_sel;
    case WG_SPEED: return g_speed; case WG_RUNNING: return g_fxpos >= 0; case WG_FROZEN: return g_frozen; case WG_HOLDING: return g_holding;
    case WG_LOADING: return (g_want[0].cell >= 0 && !g_want[0].loaded) || (g_want[1].cell >= 0 && !g_want[1].loaded);
    case WG_FIELDS: return (int)g_fields; case WG_FRAMES: return (int)g_frames; case WG_PAGES: return panel_pages(g_ncells);
    case WG_TBAR_MILLI: return (int)(g_tbar * 1000); case WG_DRAGGING: return g_dragging; case WG_BUSY: return busy();
    case WG_PROGRESS_MILLI: return (int)(g_progress * 1000);
    }
    return 0;
}

/* ------------------------------------------------------------------ life */
WE_API int we_init(void) {
    if (g_card) return 1;
    g_card = tc_card_create(TC_ORIGINAL);
    if (!g_card) return 0;
    tc_card_set_live_record(g_card, 0);                    /* the banks are stills here: the recorded effects' live digitising must not overwrite them */
    for (int n = 0; n < 4; n++) { for (size_t i = 0; i < NPIX; i++) g_inpic[n][i] = 0xFF000000u; tc_card_set_input(g_card, n, g_inpic[n]); }
    g_panel = panel_create();
    request_cut();
    status("Original card, Toaster 2.0 effects.");
    return g_panel != NULL;
}
/* Inflate a zlib stream the page fetched (the skin, the grid, a framestore): the length, or -1; the bytes at we_inflated(). */
static uint8_t *g_inf; static size_t g_inf_len;
WE_API int we_inflate(const uint8_t *data, size_t len) { free(g_inf); g_inf = tc_zlib_inflate(data, len, &g_inf_len); if (!g_inf) g_inf_len = 0; return g_inf ? (int)g_inf_len : -1; }
WE_API const uint8_t *we_inflated(void) { return g_inf; }
WE_API void *we_alloc(size_t n) { return malloc(n); }
WE_API void we_release(void *p) { free(p); }
