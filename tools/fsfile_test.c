/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fsfile_test: load every framestore file given, decode the bank through the card's own decoder to a PPM
   beside a reference PPM, report the match, and round-trip the file through the writer.
   usage: fsfile_test OUTDIR file.fs [file.fs ...]   (a reference REF/<name>.ppm is compared when present) */
#include "../libtoastercard/tc_fsfile.h"
#include "../libtoastercard/tc_card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static tc_framestore fs;
static uint8_t *read_ppm(const char *path, int *w, int *h) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    int mx; if (fscanf(f, "P6 %d %d %d", w, h, &mx) != 3) { fclose(f); return NULL; } fgetc(f);
    uint8_t *d = malloc((size_t)*w * *h * 3); fread(d, 1, (size_t)*w * *h * 3, f); fclose(f); return d;
}
int main(int argc, char **argv) {
    if (argc < 3) return 1;
    const char *outdir = argv[1];
    if (getenv("FS10X")) tc_fsfile_tune(atoi(getenv("FS10X")), getenv("FS10SWAP") ? atoi(getenv("FS10SWAP")) : 0, getenv("FS10DY") ? atoi(getenv("FS10DY")) : 0);
    for (int a = 2; a < argc; a++) {
        const char *path = argv[a]; const char *nm = strrchr(path, '\\'); nm = nm ? nm + 1 : path;
        char parent[200] = ""; { const char *e = nm - 1; const char *b = e; while (b > path && b[-1] != '\\') b--; if (e > b) { size_t k = (size_t)(e - b); if (k > 199) k = 199; memcpy(parent, b, k); parent[k] = 0; } }
        tc_fsfile_info info; int r = tc_fsfile_load(path, &fs, 0, &info);
        if (r) { printf("%-40s load error %d\n", nm, r); continue; }
        int rows = info.form == TC_FSFILE_10 ? 482 : 480; int dy = info.form == TC_FSFILE_10 ? (getenv("FS10DY") ? atoi(getenv("FS10DY")) : TC_FS10_DY) : 0;
        tc_rgba *pic = malloc(sizeof(tc_rgba) * TC_PICTURE_W * rows); tc_fs_picture(&fs, 0, rows, pic);
        char out[600]; snprintf(out, sizeof out, "%s\\%s__%s.ppm", outdir, parent, nm);
        FILE *f = fopen(out, "wb"); fprintf(f, "P6 %d %d 255\n", TC_PICTURE_W, rows);
        for (int i = 0; i < TC_PICTURE_W * rows; i++) { fputc(tc_rgba_r(pic[i]), f); fputc(tc_rgba_g(pic[i]), f); fputc(tc_rgba_b(pic[i]), f); }
        fclose(f);
        /* the reference: John's decode of the same file, 752x480 or 736x482 */
        char ref[600]; snprintf(ref, sizeof ref, "%s\\ref\\%s__%s.ppm", outdir, parent, nm); int rw, rh; uint8_t *rp = read_ppm(ref, &rw, &rh);
        double diff = -1, best = 1e9; int bestdx = 0;
        if (rp) {
            int x0 = info.form == TC_FSFILE_10 ? TC_FS10_X : 0;
            for (int dx = -4; dx <= 4; dx++) {        /* find the horizontal offset of best match too */
                double s = 0; long n = 0;
                for (int y = 0; y < rh && y < rows; y++) for (int x = 8; x < rw - 8; x++) {
                    int px = x + x0 + dx; if (px < 0 || px >= TC_PICTURE_W) continue;
                    if (y + dy < 0 || y + dy >= rows) continue; tc_rgba p = pic[(y + dy) * TC_PICTURE_W + px]; const uint8_t *q = rp + ((size_t)y * rw + x) * 3;
                    s += abs(tc_rgba_r(p) - q[0]) + abs(tc_rgba_g(p) - q[1]) + abs(tc_rgba_b(p) - q[2]); n += 3;
                }
                s /= n; if (s < best) { best = s; bestdx = dx; }
                if (dx == 0) diff = s;
            }
            free(rp);
        }
        /* round trip: write in the file's own form, read back, compare the bank */
        size_t n = tc_fsfile_write(NULL, 0, &fs, 0, info.form, info.name); uint8_t *d = malloc(n); tc_fsfile_write(d, n, &fs, 0, info.form, info.name);
        static tc_framestore fs2; tc_fsfile_info i2; int rr = tc_fsfile_parse(d, n, &fs2, 0, &i2);
        int same = rr == 0 && memcmp(fs.data[0], fs2.data[0], sizeof fs.data[0]) == 0;
        /* byte-exact against the original when it was uncompressed */
        int exact = -1;
        if (!info.compressed) { FILE *g = fopen(path, "rb"); fseek(g, 0, SEEK_END); long len = ftell(g); fseek(g, 0, SEEK_SET);
            uint8_t *o = malloc(len); fread(o, 1, len, g); fclose(g);
            exact = (size_t)len >= n && memcmp(o, d, n) == 0; free(o); }
        /* the other form too */
        int other = info.form == TC_FSFILE_10 ? TC_FSFILE_20 : TC_FSFILE_10;
        size_t n2 = tc_fsfile_write(NULL, 0, &fs, 0, other, NULL); uint8_t *d2 = malloc(n2); tc_fsfile_write(d2, n2, &fs, 0, other, NULL);
        static tc_framestore fs3; int r3 = tc_fsfile_parse(d2, n2, &fs3, 0, NULL);
        printf("%-28.28s/%-28.28s %s %dx%d%s  ref diff %.1f (best %.1f at dx %+d)  roundtrip %s  bytes-exact %s  other form %s\n", parent, nm,
               info.form == TC_FSFILE_10 ? "1.0" : "2.0", info.w, info.h, info.compressed ? " packed" : "", diff, best, bestdx,
               same ? "ok" : "DIFF", exact < 0 ? "n/a" : exact ? "yes" : "NO", r3 == 0 ? "reads" : "FAILS");
        free(d); free(d2); free(pic);
    }
    return 0;
}
