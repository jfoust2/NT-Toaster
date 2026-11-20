/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A stand-in host for testing "NT-Toaster Wipes.aex" without After Effects: loads the plug-in, sends it
 * GLOBAL_SETUP and PARAMS_SETUP (prints the parameters), then RENDER with two 1920x1080 pictures as the
 * outgoing layer and the incoming layer.
 *   host_test PLUGIN.aex A.ppm B.ppm OUTPREFIX  item completion mode speed deep [item completion mode speed deep ...]
 * item is the Effect menu item (1-based), mode 1 Authentic / 2 Clean, speed 1 default .. 4 F, deep 0 / 1 (16 bpc).
 */
#include "AEConfig.h"
#include "entry.h"
#include "AE_Effect.h"
#include "AE_EffectCB.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <string>

typedef PF_Err (*Main_t)(PF_Cmd, PF_InData *, PF_OutData *, PF_ParamDef **, PF_LayerDef *);
static std::vector<PF_ParamDef> g_defs;
static std::vector<std::string> g_popups;
static PF_LayerDef *g_incoming;

static PF_Err add_param(PF_ProgPtr, PF_ParamIndex, PF_ParamDefPtr def) {
    g_defs.push_back(*def);
    g_popups.push_back(def->param_type == PF_Param_POPUP ? def->u.pd.u.namesptr : "");
    return PF_Err_NONE;
}
static PF_Err checkout_param(PF_ProgPtr, PF_ParamIndex index, A_long, A_long, A_u_long, PF_ParamDef *param) {
    memset(param, 0, sizeof *param);
    param->param_type = PF_Param_LAYER;
    if (g_incoming) param->u.ld = *g_incoming;
    (void)index;
    return PF_Err_NONE;
}
static PF_Err checkin_param(PF_ProgPtr, PF_ParamDef *) { return PF_Err_NONE; }

static bool read_ppm(const char *path, int &w, int &h, std::vector<unsigned char> &rgb) {
    FILE *f = fopen(path, "rb"); if (!f) return false;
    int mx; if (fscanf(f, "P6 %d %d %d", &w, &h, &mx) != 3) { fclose(f); return false; }
    fgetc(f); rgb.resize((size_t)w * h * 3); size_t n = fread(rgb.data(), 1, rgb.size(), f); fclose(f); return n == rgb.size();
}
static void make_world(PF_LayerDef &wd, int w, int h, bool deep, const std::vector<unsigned char> *rgb) {
    memset(&wd, 0, sizeof wd);
    wd.width = w; wd.height = h; wd.world_flags = deep ? PF_WorldFlag_DEEP : 0;
    wd.rowbytes = w * (deep ? 8 : 4);
    wd.data = (PF_PixelPtr)calloc((size_t)wd.rowbytes * h, 1);
    wd.extent_hint.right = w; wd.extent_hint.bottom = h;
    if (!rgb) return;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const unsigned char *s = &(*rgb)[((size_t)y * w + x) * 3];
        if (deep) { PF_Pixel16 *p = (PF_Pixel16 *)((char *)wd.data + (size_t)y * wd.rowbytes) + x; p->alpha = 32768; p->red = (A_u_short)(s[0] * 32768 / 255); p->green = (A_u_short)(s[1] * 32768 / 255); p->blue = (A_u_short)(s[2] * 32768 / 255); }
        else { PF_Pixel8 *p = (PF_Pixel8 *)((char *)wd.data + (size_t)y * wd.rowbytes) + x; p->alpha = 255; p->red = s[0]; p->green = s[1]; p->blue = s[2]; }
    }
}
static void write_ppm(const char *path, const PF_LayerDef &wd) {
    bool deep = (wd.world_flags & PF_WorldFlag_DEEP) != 0;
    FILE *f = fopen(path, "wb"); fprintf(f, "P6\n%d %d\n255\n", wd.width, wd.height);
    for (int y = 0; y < wd.height; y++) for (int x = 0; x < wd.width; x++) {
        if (deep) { PF_Pixel16 *p = (PF_Pixel16 *)((char *)wd.data + (size_t)y * wd.rowbytes) + x; fputc(p->red * 255 / 32768, f); fputc(p->green * 255 / 32768, f); fputc(p->blue * 255 / 32768, f); }
        else { PF_Pixel8 *p = (PF_Pixel8 *)((char *)wd.data + (size_t)y * wd.rowbytes) + x; fputc(p->red, f); fputc(p->green, f); fputc(p->blue, f); }
    }
    fclose(f);
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: host_test PLUGIN A.ppm B.ppm OUT [item completion mode speed deep]...\n"); return 2; }
    HMODULE m = LoadLibraryA(argv[1]);
    if (!m) { fprintf(stderr, "cannot load %s (%lu)\n", argv[1], GetLastError()); return 1; }
    Main_t main_fn = (Main_t)GetProcAddress(m, "EffectMain");
    if (!main_fn) { fprintf(stderr, "no EffectMain\n"); return 1; }
    static _PF_UtilCallbacks utils; memset(&utils, 0, sizeof utils); utils.ansi.sprintf = sprintf;
    PF_InData in; memset(&in, 0, sizeof in);
    in.appl_id = 'FXTC'; in.utils = &utils;
    in.inter.add_param = add_param; in.inter.checkout_param = checkout_param; in.inter.checkin_param = checkin_param;
    in.time_step = 1001; in.time_scale = 30000; in.pixel_aspect_ratio.num = in.pixel_aspect_ratio.den = 1;
    in.downsample_x.num = in.downsample_x.den = in.downsample_y.num = in.downsample_y.den = 1;
    PF_OutData out; memset(&out, 0, sizeof out);

    PF_Err e = main_fn(PF_Cmd_GLOBAL_SETUP, &in, &out, NULL, NULL);
    printf("GLOBAL_SETUP err %d version 0x%x flags 0x%x flags2 0x%x %s\n", (int)e, (unsigned)out.my_version, (unsigned)out.out_flags, (unsigned)out.out_flags2, out.return_msg);
    PF_ParamDef input; memset(&input, 0, sizeof input); g_defs.push_back(input); g_popups.push_back("");
    e = main_fn(PF_Cmd_PARAMS_SETUP, &in, &out, NULL, NULL);
    printf("PARAMS_SETUP err %d num_params %d\n", (int)e, (int)out.num_params);
    for (size_t k = 1; k < g_defs.size(); k++) {
        const PF_ParamDef &d = g_defs[k];
        printf("  %zu  %-24s type %d", k, d.PF_DEF_NAME, (int)d.param_type);
        if (d.param_type == PF_Param_POPUP) {
            std::string s = g_popups[k]; printf("  %d choices, default %d: %.90s%s", (int)d.u.pd.num_choices, (int)d.u.pd.dephault, s.c_str(), s.size() > 90 ? "..." : "");
            int bars = 0; for (char c : s) bars += c == '|'; if (bars + 1 != d.u.pd.num_choices) printf("  MISMATCH (%d items)", bars + 1);
        }
        printf("\n");
    }
    out.return_msg[0] = 0;
    e = main_fn(PF_Cmd_ABOUT, &in, &out, NULL, NULL); printf("ABOUT: %s\n", out.return_msg);

    int w, h, w2, h2; std::vector<unsigned char> a, b;
    if (!read_ppm(argv[2], w, h, a) || !read_ppm(argv[3], w2, h2, b)) { fprintf(stderr, "bad inputs\n"); return 1; }
    for (int i = 5; i + 4 < argc; i += 5) {
        int item = atoi(argv[i]), mode = atoi(argv[i + 2]), speed = atoi(argv[i + 3]); double completion = atof(argv[i + 1]); bool deep = atoi(argv[i + 4]) != 0;
        PF_LayerDef la, lb, lo; make_world(la, w, h, deep, &a); make_world(lb, w2, h2, deep, &b); make_world(lo, w, h, deep, NULL);
        g_incoming = &lb;
        std::vector<PF_ParamDef> p(g_defs.begin(), g_defs.end());
        p[0].param_type = PF_Param_LAYER; p[0].u.ld = la;
        p[1].u.pd.value = item; p[2].u.fs_d.value = completion; p[4].u.pd.value = mode; p[5].u.pd.value = speed;
        p[6].u.pd.value = 1; p[7].u.fs_d.value = 0; p[8].u.pd.value = 1;
        std::vector<PF_ParamDef *> pp; for (auto &x : p) pp.push_back(&x);
        out.return_msg[0] = 0;
        DWORD t0 = GetTickCount();
        e = main_fn(PF_Cmd_RENDER, &in, &out, pp.data(), &lo);
        DWORD t1 = GetTickCount();
        char path[512]; snprintf(path, sizeof path, "%s-%d-%g-%d-%d%s.ppm", argv[4], item, completion, mode, speed, deep ? "-16" : "");
        write_ppm(path, lo);
        printf("RENDER item %d completion %g mode %d speed %d %s: err %d, %lu ms %s -> %s\n", item, completion, mode, speed, deep ? "16bpc" : "8bpc", (int)e, t1 - t0, out.return_msg, path);
        free(la.data); free(lb.data); free(lo.data);
    }
    return 0;
}
