/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The After Effects plug-in's core, run natively.
 *   tw_test classify [--write]            which effects move the picture (all, at M); --write stores the flags in build\scripts.bin
 *   tw_test render CELL SPEED A.ppm B.ppm OUTPREFIX [completion...]
 *                                         Authentic and Clean frames (752x480; Clean composed from the maps with A and B)
 *   tw_test bench CELL SPEED              time per frame at the end of the effect
 */
#include "tw_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = (uint8_t *)malloc((size_t)len); if (fread(d, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(d); return NULL; }
    fclose(f); *n = (size_t)len; return d;
}
static tc_rgba *read_ppm(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    int w, h, mx; if (fscanf(f, "P6 %d %d %d", &w, &h, &mx) != 3 || w != TW_W || h != TW_H) { fclose(f); return NULL; }
    fgetc(f);
    tc_rgba *p = (tc_rgba *)malloc(TW_NPIX * sizeof *p);
    for (size_t i = 0; i < TW_NPIX; i++) { int r = fgetc(f), g = fgetc(f), b = fgetc(f); p[i] = tc_rgba_make((uint8_t)r, (uint8_t)g, (uint8_t)b); }
    fclose(f); return p;
}
static void write_ppm(const char *path, const tc_rgba *p) {
    FILE *f = fopen(path, "wb"); fprintf(f, "P6\n%d %d\n255\n", TW_W, TW_H);
    for (size_t i = 0; i < TW_NPIX; i++) { fputc(p[i] & 0xFF, f); fputc((p[i] >> 8) & 0xFF, f); fputc((p[i] >> 16) & 0xFF, f); }
    fclose(f);
}
static int find(const char *cell) { for (int i = 0; i < tw_count(); i++) if (!strcmp(tw_get_info(i)->cell, cell)) return i; return -1; }
static int speed_of(const char *s) { return s[0] == 'S' ? 0 : s[0] == 'M' ? 1 : s[0] == 'F' ? 2 : -1; }

int main(int argc, char **argv) {
    const char *packpath = "build\\scripts.bin";
    size_t n = 0; uint8_t *pack = slurp(packpath, &n);
    if (!pack || !tw_open(pack, n)) { fprintf(stderr, "cannot open %s\n", packpath); return 1; }
    if (argc >= 2 && !strcmp(argv[1], "classify")) {
        int write = argc >= 3 && !strcmp(argv[2], "--write"), moves = 0;
        for (int i = 0; i < tw_count(); i++) {
            const tw_info *t = tw_get_info(i);
            int s = tw_speed(i, 1); tc_fx *fx = tw_acquire(i, s);
            if (!fx) { printf("%s %-24s cannot unpack\n", t->cell, t->label); continue; }
            int fr = -1; double score = 0; int m = tw_classify(fx, &fr, &score);
            tw_release(fx);
            printf("%s %-24s %c fields %4d  %s  worst %.3f at %d\n", t->cell, t->label, "SMF"[s], t->fields[s], m ? "MOVES" : "wipe ", score, fr);
            fflush(stdout);
            moves += m;
            if (write) tw_set_flags(pack, i, (t->flags & ~TW_FLAG_MOVES) | (m ? TW_FLAG_MOVES : 0));
        }
        printf("%d of %d move the picture\n", moves, tw_count());
        if (write) { FILE *f = fopen(packpath, "wb"); fwrite(pack, 1, n, f); fclose(f); printf("flags written to %s\n", packpath); }
        return 0;
    }
    if (argc >= 7 && !strcmp(argv[1], "render")) {
        int i = find(argv[2]); if (i < 0) { fprintf(stderr, "no effect %s\n", argv[2]); return 1; }
        int s = tw_speed(i, speed_of(argv[3]));
        tc_rgba *a = read_ppm(argv[4]), *b = read_ppm(argv[5]);
        if (!a || !b) { fprintf(stderr, "inputs must be 752x480 P6\n"); return 1; }
        tc_fx *fx = tw_acquire(i, s); int run = tw_run_fields(fx);
        tc_rgba *out = (tc_rgba *)malloc(TW_NPIX * sizeof *out);
        float *al = (float *)malloc(TW_NPIX * 4), *be = (float *)malloc(TW_NPIX * 4), *ga = (float *)malloc(TW_NPIX * 12);
        for (int c = 7; c < argc; c++) {
            double t = atof(argv[c]); int k = (int)(t * (run - 1) + 0.5);
            char path[512];
            tw_authentic(fx, k, a, b, out); snprintf(path, sizeof path, "%s-auth-%s.ppm", argv[6], argv[c]); write_ppm(path, out);
            tw_clean(fx, k, al, be, ga);
            for (size_t p = 0; p < TW_NPIX; p++) {
                float rgb[3];
                for (int ch = 0; ch < 3; ch++) {
                    float va = (float)((a[p] >> (8 * ch)) & 0xFF) / 255.0f, vb = (float)((b[p] >> (8 * ch)) & 0xFF) / 255.0f;
                    float v = al[p] * va + be[p] * vb + ga[3 * p + ch]; rgb[ch] = v < 0 ? 0 : v > 1 ? 1 : v;
                }
                out[p] = tc_rgba_make((uint8_t)(rgb[0] * 255 + 0.5f), (uint8_t)(rgb[1] * 255 + 0.5f), (uint8_t)(rgb[2] * 255 + 0.5f));
            }
            snprintf(path, sizeof path, "%s-clean-%s.ppm", argv[6], argv[c]); write_ppm(path, out);
        }
        printf("%s %s at %c: %d run fields, flags %d\n", tw_get_info(i)->cell, tw_get_info(i)->label, "SMF"[s], run, tw_get_info(i)->flags);
        tw_release(fx);
        return 0;
    }
    if (argc >= 4 && !strcmp(argv[1], "bench")) {
        int i = find(argv[2]); int s = tw_speed(i, speed_of(argv[3]));
        tc_fx *fx = tw_acquire(i, s); int run = tw_run_fields(fx);
        tc_rgba *a = (tc_rgba *)calloc(TW_NPIX, 4), *b = (tc_rgba *)calloc(TW_NPIX, 4), *out = (tc_rgba *)malloc(TW_NPIX * 4);
        float *al = (float *)malloc(TW_NPIX * 4), *be = (float *)malloc(TW_NPIX * 4), *ga = (float *)malloc(TW_NPIX * 12);
        clock_t t0 = clock(); tw_authentic(fx, run - 1, a, b, out); clock_t t1 = clock(); tw_clean(fx, run - 1, al, be, ga); clock_t t2 = clock();
        printf("%s at %c, %d run fields: Authentic last frame %.0f ms, Clean %.0f ms\n", argv[2], "SMF"[s], run, (t1 - t0) * 1000.0 / CLOCKS_PER_SEC, (t2 - t1) * 1000.0 / CLOCKS_PER_SEC);
        return 0;
    }
    fprintf(stderr, "usage: tw_test classify [--write] | render CELL S|M|F A.ppm B.ppm OUT t... | bench CELL S|M|F\n");
    return 2;
}
