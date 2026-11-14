/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fxrender — play Toaster effect field scripts through libtoastercard and write the Program frames.
 *
 * Usage: fxrender OUT_PREFIX INPUT1.ppm INPUT2.ppm SCRIPT.fxs [SCRIPT.fxs ...] [--hold N] [--bench]
 *   INPUTn.ppm   752x480 binary PPM (P6): the pictures on video inputs 1 and 2
 *   OUT_PREFIX   frames are written as OUT_PREFIX%05d.ppm (752x480), one per composed frame
 *   --hold N     frames to hold between effects (default 20)
 *   --bench      do not write frames, just time the engine
 *
 * The scripts play one after another the way a switcher would use them: Program starts on input 1 and
 * Preview on input 2; each effect is selected (select part), run (run part), and the buses then swap,
 * with a cut to the live input in between so every effect starts from a clean state.
 */
#include "../libtoastercard/tc_fx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static tc_rgba *load_ppm(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return NULL; }
    int w = 0, h = 0, maxv = 0;
    if (fscanf(f, "P6 %d %d %d", &w, &h, &maxv) != 3 || w != TC_PICTURE_W || h != TC_PICTURE_H || maxv != 255) {
        fprintf(stderr, "%s: need a 752x480 P6 PPM\n", path); fclose(f); return NULL;
    }
    fgetc(f);
    tc_rgba *pic = (tc_rgba *)malloc(sizeof(tc_rgba) * TC_PICTURE_PIXELS);
    uint8_t *row = (uint8_t *)malloc((size_t)w * 3);
    for (int y = 0; y < h; y++) {
        if (fread(row, 3, (size_t)w, f) != (size_t)w) { fprintf(stderr, "%s: short file\n", path); break; }
        for (int x = 0; x < w; x++) pic[(size_t)y * w + x] = tc_rgba_make(row[3 * x], row[3 * x + 1], row[3 * x + 2]);
    }
    free(row); fclose(f);
    return pic;
}

static void save_ppm(const char *prefix, int n, const tc_rgba *pic) {
    char path[1024];
    snprintf(path, sizeof path, "%s%05d.ppm", prefix, n);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", TC_PICTURE_W, TC_PICTURE_H);
    uint8_t *row = (uint8_t *)malloc(TC_PICTURE_W * 3);
    for (int y = 0; y < TC_PICTURE_H; y++) {
        for (int x = 0; x < TC_PICTURE_W; x++) {
            tc_rgba p = pic[(size_t)y * TC_PICTURE_W + x];
            row[3 * x] = tc_rgba_r(p); row[3 * x + 1] = tc_rgba_g(p); row[3 * x + 2] = tc_rgba_b(p);
        }
        fwrite(row, 3, TC_PICTURE_W, f);
    }
    free(row); fclose(f);
}

/* One idle field as the Switcher 2.0 sends it between effects: a six-line header burst that puts the
   fader on a plain cut (CDS = Cd, CD = FF) with Program = `main_in` and Preview = `prev_in`, address
   headers on the other picture lines, background everywhere. */
static int idle_field(tc_card *c, int main_in, int prev_in, int with_burst) {
    tc_rgba line[TC_LINE_PIXELS];
    tc_rgba bg = tc_rgba_make(0x77, 0x77, 0x66);
    for (int p = 0; p < TC_LINE_PIXELS; p++) line[p] = bg;
    int am = main_in - 1, pv = prev_in - 1;
    tc_header burst[6] = {
        { 0x8F00, 0x7400, 0x0000, 0x0F00 }, { 0x9F00, 0xFF00, 0x1700, 0x0F00 },
        { (uint16_t)(0xA000 | (am << 8)), 0xF000, (uint16_t)(0x2000 | (am << 8)), 0x0F00 },
        { 0x4C00, (uint16_t)(0xF000 | (pv << 8)), 0x3800, 0x0F00 },
        { 0xB000, 0xF800, 0x4800, 0x0F00 }, { 0x8F00, 0x7500, 0x5100, 0x0F00 } };
    for (int vpos = 20; vpos < 305; vpos++) {
        int row = vpos - 21;
        tc_header h = { 0, 0, 0, 0 };
        if (row >= 0 && row < 241) {
            if (with_burst && row < 6) h = burst[row];
            else { h.r = 0xF000; h.g = 0x7000; h.b = (uint16_t)((row & 15) << 12); h.i = (uint16_t)((row >> 4) << 12); }
        }
        tc_card_line(c, vpos, h, line);
    }
    return tc_card_end_field(c);
}

int main(int argc, char **argv) {
    int hold = 20, bench = 0, nscripts = 0;
    const char *scripts[256];
    if (argc < 5) { fprintf(stderr, "usage: fxrender OUT_PREFIX IN1.ppm IN2.ppm SCRIPT.fxs... [--hold N] [--bench]\n"); return 2; }
    const char *prefix = argv[1];
    tc_rgba *in1 = load_ppm(argv[2]), *in2 = load_ppm(argv[3]);
    if (!in1 || !in2) return 1;
    for (int i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "--hold") && i + 1 < argc) hold = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--bench")) bench = 1;
        else if (nscripts < 256) scripts[nscripts++] = argv[i];
    }
    tc_card *card = tc_card_create(TC_ORIGINAL);
    tc_card_set_input(card, 0, in1); tc_card_set_input(card, 1, in2);
    int main_in = 1, prev_in = 2, frames = 0, fields = 0;
    clock_t t0 = clock();
    for (int k = 0; k < hold; k++) { if (idle_field(card, main_in, prev_in, k < 2) == 1 && !bench) save_ppm(prefix, frames, tc_card_program(card)); frames += (k & 1); fields++; }
    frames = 0; fields = 0;
    /* restart counting cleanly: replay the hold so frame numbering is simple */
    tc_card_destroy(card); card = tc_card_create(TC_ORIGINAL);
    tc_card_set_input(card, 0, in1); tc_card_set_input(card, 1, in2);
    t0 = clock();
    for (int s = -1; s < nscripts; s++) {
        if (s >= 0) {
            tc_fx *fx = tc_fx_load_file(scripts[s]);
            if (!fx) { fprintf(stderr, "cannot load %s\n", scripts[s]); continue; }
            int n = tc_fx_fields(fx);
            for (int k = tc_fx_select_fields(fx); k < n; k++) {      /* the run part only */
                int done = tc_fx_play_field(fx, k, card, main_in, prev_in); fields++;
                if (done == 1) { if (!bench) save_ppm(prefix, frames, tc_card_program(card)); frames++; }
            }
            printf("%-40s %4d fields (%d select)\n", scripts[s], n, tc_fx_select_fields(fx));
            tc_fx_free(fx);
            int t = main_in; main_in = prev_in; prev_in = t;      /* the transition swapped the buses */
        }
        for (int k = 0; k < hold; k++) {                          /* cut to the live input and hold */
            int done = idle_field(card, main_in, prev_in, k < 2); fields++;
            if (done == 1) { if (!bench) save_ppm(prefix, frames, tc_card_program(card)); frames++; }
        }
    }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("%d fields, %d frames in %.2f s = %.0f fields/s (%.1fx real time at 59.94)%s\n", fields, frames, secs,
           secs > 0 ? fields / secs : 0.0, secs > 0 ? fields / secs / 59.94 : 0.0, bench ? "" : " incl. writing frames");
    tc_card_destroy(card); free(in1); free(in2);
    return 0;
}
