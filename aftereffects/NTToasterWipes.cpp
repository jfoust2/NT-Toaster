/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster Wipes: the Video Toaster 2.0's transitions as an After Effects effect.
 *
 * Apply it to the outgoing layer, pick the incoming layer and an effect, and keyframe Transition Completion
 * from 0 to 100 % (or let the effect run in Toaster real time from a start time). The effect's fields are the
 * real Switcher's, recorded from the emulator and played into NT-Toaster's model of the original card
 * (libtoastercard), the same as NT-Toaster, its OBS plug-in and its web version.
 *
 * Authentic: the card's own Program picture, 752 x 480 composite NTSC, scaled to the layer.
 * Clean: the effect's per-pixel mix of the two layers (and the colours the Switcher adds) applied to the layers at
 * their own resolution. Effects that move the picture (DVEs, marked in the menu) play Authentic in both modes.
 *
 * The recordings (Toaster 2.0, pages A-F and NT-Toaster's party page G, at S, M and F) are inside the .aex.
 * The After Effects SDK is Adobe's; this file includes its headers only.
 */
#include "AEConfig.h"
#include "entry.h"
#include "AE_Effect.h"
#include "AE_EffectCB.h"
#include "AE_Macros.h"
#include "Param_Utils.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vector>
#include <string>
extern "C" {
#include "tw_core.h"
}

#define MAJOR_VERSION 0
#define MINOR_VERSION 2
#define BUG_VERSION 0
#define STAGE_VERSION PF_Stage_RELEASE
#define BUILD_VERSION 1
#define IDR_SCRIPTS 101

enum { P_INPUT = 0, P_EFFECT, P_COMPLETION, P_LAYER, P_MODE, P_SPEED, P_TIMING, P_START, P_FRAME, P_COUNT };
enum { ID_EFFECT = 1, ID_COMPLETION, ID_LAYER, ID_MODE, ID_SPEED, ID_TIMING, ID_START, ID_FRAME };

static int g_ready = 0;
static std::string g_menu;                  /* the Effect popup: "A11 ...|A12 ...|(-|A21 ..." */
static std::vector<int> g_menu_fx;          /* popup item (0-based) -> effect index, -1 for a separator */

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData *in_data, PF_OutData *out_data, PF_ParamDef *params[], PF_LayerDef *output);

static int open_pack(void) {
    if (g_ready) return 1;
    HMODULE mod = NULL;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&open_pack, &mod)) return 0;
    HRSRC r = FindResourceA(mod, MAKEINTRESOURCEA(IDR_SCRIPTS), MAKEINTRESOURCEA(10) /* RT_RCDATA */);
    if (!r) return 0;
    HGLOBAL h = LoadResource(mod, r);
    const uint8_t *data = h ? (const uint8_t *)LockResource(h) : NULL;
    if (!data || !tw_open(data, SizeofResource(mod, r))) return 0;
    g_menu.clear(); g_menu_fx.clear();
    char page = 0;
    for (int i = 0; i < tw_count(); i++) {
        const tw_info *t = tw_get_info(i);
        if (page && t->cell[0] != page) { g_menu += "(-|"; g_menu_fx.push_back(-1); }
        page = t->cell[0];
        std::string item = std::string(t->cell) + "  " + t->label;
        for (auto &c : item) if (c == '|') c = '/';
        if (t->flags & TW_FLAG_MOVES) item += "  (DVE)";
        g_menu += item + "|"; g_menu_fx.push_back(i);
    }
    if (!g_menu.empty()) g_menu.pop_back();
    g_ready = 1;
    return 1;
}

static PF_Err About(PF_InData *in_data, PF_OutData *out_data) {
    PF_SPRINTF(out_data->return_msg, "NT-Toaster Wipes %d.%d.%d\rThe Video Toaster 2.0 transitions, played by NT-Toaster's model of the original card.\r%d effects. GPL-3.0-or-later.\rhttps://github.com/jfoust2/NT-Toaster",
               MAJOR_VERSION, MINOR_VERSION, BUG_VERSION, tw_count());
    return PF_Err_NONE;
}

static PF_Err GlobalSetup(PF_InData *in_data, PF_OutData *out_data) {
    out_data->my_version = PF_VERSION(MAJOR_VERSION, MINOR_VERSION, BUG_VERSION, STAGE_VERSION, BUILD_VERSION);
    out_data->out_flags = PF_OutFlag_DEEP_COLOR_AWARE | PF_OutFlag_NON_PARAM_VARY;
    out_data->out_flags2 = PF_OutFlag2_SUPPORTS_THREADED_RENDERING;
    if (!open_pack()) {
        PF_SPRINTF(out_data->return_msg, "NT-Toaster Wipes: the effect recordings inside the plug-in could not be read.");
        out_data->out_flags |= PF_OutFlag_DISPLAY_ERROR_MESSAGE;
    }
    return PF_Err_NONE;
}

static PF_Err ParamsSetup(PF_InData *in_data, PF_OutData *out_data) {
    PF_ParamDef def;
    open_pack();
    /* default: B23 Diag Blinds if present, else the first effect */
    int dflt = 1;
    for (size_t k = 0; k < g_menu_fx.size(); k++) if (g_menu_fx[k] >= 0 && !strcmp(tw_get_info(g_menu_fx[k])->cell, "B23")) { dflt = (int)k + 1; break; }
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Effect", g_menu_fx.empty() ? 1 : (int)g_menu_fx.size(), dflt, g_menu.empty() ? "(no recordings)" : g_menu.c_str(), ID_EFFECT);
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX("Transition Completion", 0, 100, 0, 100, 0, PF_Precision_TENTHS, PF_ValueDisplayFlag_PERCENT, 0, ID_COMPLETION);
    AEFX_CLR_STRUCT(def);
    PF_ADD_LAYER("Incoming Layer", PF_LayerDefault_NONE, ID_LAYER);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Mode", 2, 1, "Authentic (NTSC card)|Clean (layer resolution)", ID_MODE);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Recording", 4, 1, "Effect's default speed|Slow|Medium|Fast", ID_SPEED);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Timing", 2, 1, "Transition Completion|Toaster real time from Start", ID_TIMING);
    AEFX_CLR_STRUCT(def);
    PF_ADD_FLOAT_SLIDERX("Start (seconds)", 0, 36000, 0, 60, 0, PF_Precision_HUNDREDTHS, PF_ValueDisplayFlag_NONE, 0, ID_START);
    AEFX_CLR_STRUCT(def);
    PF_ADD_POPUP("Frame", 2, 1, "Stretch to the layer|4:3 in the middle", ID_FRAME);
    out_data->num_params = P_COUNT;
    return PF_Err_NONE;
}

/* ---------------------------------------------------------------- pixels */
struct World {
    const PF_LayerDef *w; int deep;
    int ok() const { return w && w->data && w->width > 0 && w->height > 0; }
    /* straight pixel at integer coordinates, 0..1, clamped to the edge */
    void get(int x, int y, float px[4]) const {
        x = x < 0 ? 0 : x >= w->width ? w->width - 1 : x; y = y < 0 ? 0 : y >= w->height ? w->height - 1 : y;
        const char *row = (const char *)w->data + (ptrdiff_t)y * w->rowbytes;
        if (deep) { const PF_Pixel16 *p = (const PF_Pixel16 *)row + x; px[0] = p->red / 32768.0f; px[1] = p->green / 32768.0f; px[2] = p->blue / 32768.0f; px[3] = p->alpha / 32768.0f; }
        else { const PF_Pixel8 *p = (const PF_Pixel8 *)row + x; px[0] = p->red / 255.0f; px[1] = p->green / 255.0f; px[2] = p->blue / 255.0f; px[3] = p->alpha / 255.0f; }
    }
    /* bilinear at (fx, fy) in pixel units (pixel centres at +0.5) */
    void bilinear(float fx, float fy, float px[4]) const {
        fx -= 0.5f; fy -= 0.5f;
        int x0 = (int)floorf(fx), y0 = (int)floorf(fy); float tx = fx - x0, ty = fy - y0;
        float a[4], b[4], c[4], d[4]; get(x0, y0, a); get(x0 + 1, y0, b); get(x0, y0 + 1, c); get(x0 + 1, y0 + 1, d);
        for (int k = 0; k < 4; k++) px[k] = (a[k] * (1 - tx) + b[k] * tx) * (1 - ty) + (c[k] * (1 - tx) + d[k] * tx) * ty;
    }
};
static void put(PF_LayerDef *o, int deep, int x, int y, const float px[4]) {
    char *row = (char *)o->data + (ptrdiff_t)y * o->rowbytes;
    float v[4]; for (int k = 0; k < 4; k++) v[k] = px[k] < 0 ? 0 : px[k] > 1 ? 1 : px[k];
    if (deep) { PF_Pixel16 *p = (PF_Pixel16 *)row + x; p->red = (A_u_short)(v[0] * 32768 + 0.5f); p->green = (A_u_short)(v[1] * 32768 + 0.5f); p->blue = (A_u_short)(v[2] * 32768 + 0.5f); p->alpha = (A_u_short)(v[3] * 32768 + 0.5f); }
    else { PF_Pixel8 *p = (PF_Pixel8 *)row + x; p->red = (A_u_char)(v[0] * 255 + 0.5f); p->green = (A_u_char)(v[1] * 255 + 0.5f); p->blue = (A_u_char)(v[2] * 255 + 0.5f); p->alpha = (A_u_char)(v[3] * 255 + 0.5f); }
}

/* The picture area in the output: the whole layer, or a 4:3 box in the middle. */
struct Box { float x, y, w, h; };
static Box frame_box(const PF_LayerDef *o, int fourthree, const PF_InData *in_data) {
    Box b = { 0, 0, (float)o->width, (float)o->height };
    if (fourthree) {
        double par = in_data->pixel_aspect_ratio.den ? (double)in_data->pixel_aspect_ratio.num / in_data->pixel_aspect_ratio.den : 1.0;
        double dsx = in_data->downsample_x.den ? (double)in_data->downsample_x.num / in_data->downsample_x.den : 1.0;
        double dsy = in_data->downsample_y.den ? (double)in_data->downsample_y.num / in_data->downsample_y.den : 1.0;
        double disp_w = o->width / dsx * par, disp_h = o->height / dsy;     /* the layer as it is seen */
        if (disp_w / disp_h > 4.0 / 3.0) { double w = disp_h * 4.0 / 3.0 / par * dsx; b.x = (float)((o->width - w) / 2); b.w = (float)w; }
        else { double h = disp_w * 3.0 / 4.0 * dsy; b.y = (float)((o->height - h) / 2); b.h = (float)h; }
    }
    return b;
}

/* A layer resampled into the card's 752 x 480 input (an area average when shrinking). */
static void to_card(const World &src, int deep_out, tc_rgba *dst, const Box &box, const PF_LayerDef *o) {
    (void)deep_out;
    if (!src.ok()) { for (size_t i = 0; i < TW_NPIX; i++) dst[i] = tc_rgba_make(0, 0, 0); return; }
    /* the box is in output pixels; the source layer is mapped onto the output by size */
    float sx = (float)src.w->width / o->width, sy = (float)src.w->height / o->height;
    float stepx = box.w * sx / TW_W, stepy = box.h * sy / TW_H;
    int nx = stepx > 1 ? (int)ceilf(stepx) : 1, ny = stepy > 1 ? (int)ceilf(stepy) : 1;
    if (nx > 4) nx = 4; if (ny > 4) ny = 4;
    for (int y = 0; y < TW_H; y++) for (int x = 0; x < TW_W; x++) {
        float acc[4] = { 0, 0, 0, 0 };
        for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) {
            float fx = (box.x + (x + (i + 0.5f) / nx) * box.w / TW_W) * sx, fy = (box.y + (y + (j + 0.5f) / ny) * box.h / TW_H) * sy;
            float px[4]; src.bilinear(fx, fy, px);
            for (int k = 0; k < 3; k++) acc[k] += px[k] * px[3] + 0 * (1 - px[3]);   /* over black */
        }
        float n = (float)(nx * ny);
        dst[(size_t)y * TW_W + x] = tc_rgba_make((uint8_t)(acc[0] / n * 255 + 0.5f), (uint8_t)(acc[1] / n * 255 + 0.5f), (uint8_t)(acc[2] / n * 255 + 0.5f));
    }
}

/* bilinear on a 752 x 480 float map with `ch` channels */
static void map_at(const float *m, int ch, float fx, float fy, float *out) {
    fx -= 0.5f; fy -= 0.5f;
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy); float tx = fx - x0, ty = fy - y0;
    int xa = x0 < 0 ? 0 : x0 >= TW_W ? TW_W - 1 : x0, xb = x0 + 1 < 0 ? 0 : x0 + 1 >= TW_W ? TW_W - 1 : x0 + 1;
    int ya = y0 < 0 ? 0 : y0 >= TW_H ? TW_H - 1 : y0, yb = y0 + 1 < 0 ? 0 : y0 + 1 >= TW_H ? TW_H - 1 : y0 + 1;
    for (int k = 0; k < ch; k++) {
        float a = m[((size_t)ya * TW_W + xa) * ch + k], b = m[((size_t)ya * TW_W + xb) * ch + k], c = m[((size_t)yb * TW_W + xa) * ch + k], d = m[((size_t)yb * TW_W + xb) * ch + k];
        out[k] = (a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty;
    }
}

static void copy_layer(const World &src, PF_LayerDef *o, int deep) {
    float sx = src.ok() ? (float)src.w->width / o->width : 1, sy = src.ok() ? (float)src.w->height / o->height : 1;
    for (int y = 0; y < o->height; y++) for (int x = 0; x < o->width; x++) {
        float px[4] = { 0, 0, 0, 0 };
        if (src.ok()) { if (src.w->width == o->width && src.w->height == o->height) src.get(x, y, px); else src.bilinear((x + 0.5f) * sx, (y + 0.5f) * sy, px); }
        put(o, deep, x, y, px);
    }
}

static PF_Err Render(PF_InData *in_data, PF_OutData *out_data, PF_ParamDef *params[], PF_LayerDef *output) {
    PF_Err err = PF_Err_NONE, err2 = PF_Err_NONE;
    if (!open_pack() || g_menu_fx.empty()) { PF_SPRINTF(out_data->return_msg, "NT-Toaster Wipes: no effect recordings."); out_data->out_flags |= PF_OutFlag_DISPLAY_ERROR_MESSAGE; return PF_Err_NONE; }
    int item = params[P_EFFECT]->u.pd.value - 1;
    int fxi = item >= 0 && item < (int)g_menu_fx.size() ? g_menu_fx[item] : -1;
    if (fxi < 0) fxi = g_menu_fx[0] >= 0 ? g_menu_fx[0] : 0;
    double completion = params[P_COMPLETION]->u.fs_d.value / 100.0;
    int clean = params[P_MODE]->u.pd.value == 2;
    int want = params[P_SPEED]->u.pd.value - 2;           /* 1 default -> -1, 2 S -> 0, 3 M -> 1, 4 F -> 2 */
    int realtime = params[P_TIMING]->u.pd.value == 2;
    double start = params[P_START]->u.fs_d.value;
    int fourthree = params[P_FRAME]->u.pd.value == 2;
    int deep = PF_WORLD_IS_DEEP(output);

    PF_ParamDef incoming; AEFX_CLR_STRUCT(incoming);
    ERR(PF_CHECKOUT_PARAM(in_data, P_LAYER, in_data->current_time, in_data->time_step, in_data->time_scale, &incoming));
    if (err) return err;
    World A = { &params[P_INPUT]->u.ld, PF_WORLD_IS_DEEP(&params[P_INPUT]->u.ld) };
    World B = { incoming.u.ld.data ? &incoming.u.ld : NULL, incoming.u.ld.data ? PF_WORLD_IS_DEEP(&incoming.u.ld) : 0 };

    int sp = tw_speed(fxi, want);
    tc_fx *fx = sp >= 0 ? tw_acquire(fxi, sp) : NULL;
    int run = tw_run_fields(fx);
    int k = 0, phase = 0;                                  /* phase -1: before the transition, 1: after, 0: during */
    if (realtime) {
        double t = (double)in_data->current_time / in_data->time_scale - start;
        long f = (long)floor(t * 59.94 + 1e-6);
        phase = !fx || f < 0 ? -1 : f >= run ? 1 : 0; k = (int)f;
    } else {
        phase = !fx || completion <= 0 ? -1 : completion >= 1 ? 1 : 0;
        k = (int)(completion * (run - 1) + 0.5);
        if (phase == 0 && k < 1) k = 1;
    }
    if (phase != 0) {
        copy_layer(phase < 0 ? A : B, output, deep);
    } else {
        Box box = frame_box(output, fourthree, in_data);
        int moves = (tw_get_info(fxi)->flags & TW_FLAG_MOVES) != 0;
        if (!clean || moves) {
            tc_rgba *a = (tc_rgba *)malloc(TW_NPIX * sizeof(tc_rgba)), *b = (tc_rgba *)malloc(TW_NPIX * sizeof(tc_rgba)), *prog = (tc_rgba *)malloc(TW_NPIX * sizeof(tc_rgba));
            float *pf = (float *)malloc(TW_NPIX * 3 * sizeof(float));
            if (a && b && prog && pf) {
                to_card(A, deep, a, box, output); to_card(B, deep, b, box, output);
                tw_authentic(fx, k, a, b, prog);
                for (size_t i = 0; i < TW_NPIX; i++) { pf[3 * i] = (prog[i] & 0xFF) / 255.0f; pf[3 * i + 1] = ((prog[i] >> 8) & 0xFF) / 255.0f; pf[3 * i + 2] = ((prog[i] >> 16) & 0xFF) / 255.0f; }
                for (int y = 0; y < output->height; y++) for (int x = 0; x < output->width; x++) {
                    float px[4] = { 0, 0, 0, 1 };
                    float fx2 = (x + 0.5f - box.x) * TW_W / box.w, fy2 = (y + 0.5f - box.y) * TW_H / box.h;
                    if (fx2 >= 0 && fx2 < TW_W && fy2 >= 0 && fy2 < TW_H) map_at(pf, 3, fx2, fy2, px);
                    put(output, deep, x, y, px);
                }
            } else err = PF_Err_OUT_OF_MEMORY;
            free(a); free(b); free(prog); free(pf);
        } else {
            float *al = (float *)malloc(TW_NPIX * sizeof(float)), *be = (float *)malloc(TW_NPIX * sizeof(float)), *ga = (float *)malloc(TW_NPIX * 3 * sizeof(float));
            if (al && be && ga) {
                tw_clean(fx, k, al, be, ga);
                float sax = A.ok() ? (float)A.w->width / output->width : 1, say = A.ok() ? (float)A.w->height / output->height : 1;
                float sbx = B.ok() ? (float)B.w->width / output->width : 1, sby = B.ok() ? (float)B.w->height / output->height : 1;
                for (int y = 0; y < output->height; y++) for (int x = 0; x < output->width; x++) {
                    float px[4] = { 0, 0, 0, 1 };
                    float fx2 = (x + 0.5f - box.x) * TW_W / box.w, fy2 = (y + 0.5f - box.y) * TW_H / box.h;
                    if (fx2 >= 0 && fx2 < TW_W && fy2 >= 0 && fy2 < TW_H) {
                        float m[2], g[3], pa[4] = { 0, 0, 0, 0 }, pb[4] = { 0, 0, 0, 0 };
                        map_at(al, 1, fx2, fy2, m); map_at(be, 1, fx2, fy2, m + 1); map_at(ga, 3, fx2, fy2, g);
                        if (A.ok()) { if (A.w->width == output->width && A.w->height == output->height) A.get(x, y, pa); else A.bilinear((x + 0.5f) * sax, (y + 0.5f) * say, pa); }
                        if (B.ok()) { if (B.w->width == output->width && B.w->height == output->height) B.get(x, y, pb); else B.bilinear((x + 0.5f) * sbx, (y + 0.5f) * sby, pb); }
                        for (int c = 0; c < 3; c++) px[c] = m[0] * pa[c] + m[1] * pb[c] + g[c];
                        float rest = 1 - m[0] - m[1]; if (rest < 0) rest = 0;
                        px[3] = m[0] * pa[3] + m[1] * pb[3] + rest;
                    }
                    put(output, deep, x, y, px);
                }
            } else err = PF_Err_OUT_OF_MEMORY;
            free(al); free(be); free(ga);
        }
    }
    tw_release(fx);
    ERR2(PF_CHECKIN_PARAM(in_data, &incoming));
    return err;
}

extern "C" DllExport PF_Err PluginDataEntryFunction2(PF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr, SPBasicSuite *inSPBasicSuitePtr, const char *inHostName, const char *inHostVersion) {
    PF_Err result = PF_Err_INVALID_CALLBACK;
    result = PF_REGISTER_EFFECT_EXT2(inPtr, inPluginDataCallBackPtr, "NT-Toaster Wipes", "NTTO Toaster 2.0 Wipes", "NT-Toaster", AE_RESERVED_INFO, "EffectMain", "https://github.com/jfoust2/NT-Toaster");
    return result;
}

extern "C" DllExport PF_Err EffectMain(PF_Cmd cmd, PF_InData *in_data, PF_OutData *out_data, PF_ParamDef *params[], PF_LayerDef *output) {
    PF_Err err = PF_Err_NONE;

    try {
        switch (cmd) {
            case PF_Cmd_ABOUT: err = About(in_data, out_data); break;
            case PF_Cmd_GLOBAL_SETUP: err = GlobalSetup(in_data, out_data); break;
            case PF_Cmd_PARAMS_SETUP: err = ParamsSetup(in_data, out_data); break;
            case PF_Cmd_RENDER: err = Render(in_data, out_data, params, output); break;
            default: break;
        }
    } catch (...) { err = PF_Err_INTERNAL_STRUCT_DAMAGED; }
    return err;
}
