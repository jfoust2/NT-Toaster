/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Unit tests for tc_framestore. */
#include "../tc_framestore.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static int absdiff(int a, int b) { return a > b ? a - b : b - a; }

static void write_lines_merge_nibbles(void) {
    tc_framestore *fs = calloc(1, sizeof *fs);
    uint8_t hi[TC_LINE_PIXELS], lo[TC_LINE_PIXELS];
    for (int p = 0; p < TC_LINE_PIXELS; p++) { hi[p] = (uint8_t)(p & 0xF); lo[p] = (uint8_t)((p >> 4) & 0xF); }
    tc_fs_write_line(fs, 1, 0, 240, 1, 1, hi, TC_LINE_PIXELS);     /* NH pass, LUST set */
    tc_fs_write_line(fs, 1, 0, 240, 0, 1, lo, TC_LINE_PIXELS);     /* NL pass */
    uint8_t *line = tc_fs_line(fs, 1, 0, 240);
    for (int p = 0; p < TC_LINE_PIXELS; p += 97)
        CHECK(line[p] == (uint8_t)(((p & 0xF) << 4) | ((p >> 4) & 0xF)), "sample %d = %02X", p, line[p]);
    CHECK(tc_fs_line(fs, 0, 0, 240)[100] == 0 && tc_fs_line(fs, 1, 1, 240)[100] == 0, "other bank / copy untouched");
    /* zipper second pass (LUST clear): data lands 16 samples right, header pixels skipped */
    tc_framestore *fs2 = calloc(1, sizeof *fs2);
    uint8_t v[TC_LINE_PIXELS]; for (int p = 0; p < TC_LINE_PIXELS; p++) v[p] = 0xA;
    tc_fs_write_line(fs2, 0, 0, 10, 1, 0, v, TC_LINE_PIXELS);
    uint8_t *l2 = tc_fs_line(fs2, 0, 0, 10);
    CHECK(l2[TC_ZIPPER_SHIFT + TC_PICTURE_X0 - 1] == 0, "sample before the shifted bitmap untouched (%02X)", l2[TC_ZIPPER_SHIFT + TC_PICTURE_X0 - 1]);
    CHECK(l2[TC_ZIPPER_SHIFT + TC_PICTURE_X0] == 0xA0, "first shifted sample written (%02X)", l2[TC_ZIPPER_SHIFT + TC_PICTURE_X0]);
    CHECK(l2[TC_LINE_PIXELS - 1] == 0xA0, "last sample written");
    free(fs); free(fs2);
}

static void grab_round_trips(void) {
    tc_framestore *fs = calloc(1, sizeof *fs);
    tc_rgba *pic = malloc(sizeof(tc_rgba) * TC_PICTURE_W * TC_PICTURE_H);
    tc_rgba colours[4] = { tc_rgba_make(191, 191, 0), tc_rgba_make(0, 191, 191), tc_rgba_make(191, 0, 191), tc_rgba_make(40, 80, 160) };
    for (int y = 0; y < TC_PICTURE_H; y++)
        for (int x = 0; x < TC_PICTURE_W; x++) pic[y * TC_PICTURE_W + x] = colours[(x / 188) & 3];
    tc_fs_grab(fs, 0, pic);
    /* the stored samples sit at PICTURE_X0 and are 70..200 */
    uint8_t *l = tc_fs_line(fs, 0, 0, TC_PICTURE_LINE0 + 100);
    CHECK(l[TC_PICTURE_X0 - 1] == 0 && l[TC_PICTURE_X0] >= 60 && l[TC_PICTURE_X0] <= 200, "grab lands at PICTURE_X0 (%d, %d)", l[TC_PICTURE_X0 - 1], l[TC_PICTURE_X0]);
    tc_rgba *dec = malloc(sizeof(tc_rgba) * TC_PICTURE_W * TC_PICTURE_H);
    tc_fs_picture(fs, 0, TC_PICTURE_H, dec);
    int bad = 0;
    for (int y = 0; y < TC_PICTURE_H; y += 7)
        for (int x = 8; x < TC_PICTURE_W - 8; x += 5) {
            if ((x % 188) < 4 || (x % 188) > 183) continue;   /* skip colour edges */
            tc_rgba a = dec[y * TC_PICTURE_W + x], b = pic[y * TC_PICTURE_W + x];
            if (absdiff(tc_rgba_r(a), tc_rgba_r(b)) > 6 || absdiff(tc_rgba_g(a), tc_rgba_g(b)) > 6 || absdiff(tc_rgba_b(a), tc_rgba_b(b)) > 6) bad++;
        }
    CHECK(bad == 0, "%d decoded pixels off by more than 6", bad);
    free(fs); free(pic); free(dec);
}

int main(void) {
    write_lines_merge_nibbles();
    grab_round_trips();
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("tc_framestore: all tests passed\n");
    return 0;
}
