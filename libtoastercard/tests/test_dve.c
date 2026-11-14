/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Unit tests for tc_dve: the address map read from synthetic fields, applied to a picture. */
#include "../tc_dve.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define AMIGA_LINE0 21

/* Draw quad code q at card quad c of an Amiga line with the Warp palette (4000 card:
 * B line = r0, I line = g0; first pixel most significant). */
static void put_quad(tc_rgba *line, int c, uint8_t q) {
    for (int j = 0; j < 4; j++) {
        int b = (q >> (3 - j)) & 1, i = (q >> (7 - j)) & 1;
        line[c * 4 + j] = tc_rgba_make((uint8_t)(b ? 1 : 0), (uint8_t)(i ? 1 : 0), 0);
    }
}

/* A field whose picture rows map to source rows via L = (row+1)/2 (identity) and whose quads
 * carry Q(c) = c + shift for c in 3..190, $FF elsewhere. */
static void make_field(tc_header *hdr, uint8_t *has, tc_rgba *px, int shift, int l_offset) {
    memset(has, 0, TC_FIELD_LINES);
    for (int vpos = AMIGA_LINE0; vpos < AMIGA_LINE0 + 241; vpos++) {
        int l = (vpos - AMIGA_LINE0) + l_offset;
        tc_header h = { 0xF000, 0x8000, (uint16_t)((l & 0xF) << 12), (uint16_t)(((l >> 4) & 0xF) << 12) };
        hdr[vpos] = h; has[vpos] = 1;
        tc_rgba *line = px + (size_t)vpos * TC_LINE_PIXELS;
        for (int c = 0; c < TC_QUADS; c++) {
            int q = c + shift;
            put_quad(line, c, (uint8_t)((c >= 3 && c <= 190 && q >= 0 && q <= 191) ? q : 0xFF));
        }
    }
}

static void identity_map_reproduces_the_picture(void) {
    tc_header *hdr = calloc(TC_FIELD_LINES, sizeof *hdr); uint8_t *has = calloc(TC_FIELD_LINES, 1);
    tc_rgba *px = calloc((size_t)TC_FIELD_LINES * TC_LINE_PIXELS, sizeof(tc_rgba));
    make_field(hdr, has, px, 0, 0);
    tc_dve *d = calloc(1, sizeof *d);
    tc_dve_read_field(d, TC_4000, hdr, has, px);
    CHECK(d->rows[0] == 0 && d->rows[1] == 1 && d->rows[479] == 479, "identity rows: %d %d %d", d->rows[0], d->rows[1], d->rows[479]);
    CHECK(d->quads[0 * TC_QUADS + 50] == 50 && d->quads[100 * TC_QUADS + 190] == 190 && d->quads[0] == 0xFF, "quad codes: %d %d %02X", d->quads[50], d->quads[100 * TC_QUADS + 190], d->quads[0]);
    tc_rgba *src = malloc(sizeof(tc_rgba) * TC_PICTURE_W * TC_PICTURE_H), *out = malloc(sizeof(tc_rgba) * TC_PICTURE_W * TC_PICTURE_H);
    for (int y = 0; y < TC_PICTURE_H; y++) for (int x = 0; x < TC_PICTURE_W; x++) src[y * TC_PICTURE_W + x] = tc_rgba_make((uint8_t)x, (uint8_t)(y & 255), (uint8_t)((x * 7 + y) & 255));
    tc_dve_apply(d, src, TC_PICTURE_H, out);
    int bad = 0;
    for (int y = 0; y < TC_PICTURE_H; y += 5) for (int x = 0; x < TC_PICTURE_W; x += 3) if (out[y * TC_PICTURE_W + x] != src[y * TC_PICTURE_W + x]) bad++;
    CHECK(bad == 0, "identity apply: %d pixels differ", bad);
    /* QUAF key: everything but the $FF quads; make card quad 100 (picture x 388..391) transparent */
    for (int vpos = AMIGA_LINE0; vpos < AMIGA_LINE0 + 241; vpos++) put_quad(px + (size_t)vpos * TC_LINE_PIXELS, 100, 0xFF);
    tc_dve_read_field(d, TC_4000, hdr, has, px);
    uint8_t *key = malloc(TC_PICTURE_W * TC_PICTURE_H);
    tc_dve_key(d, 0, 200, key);
    CHECK(key[100 * TC_PICTURE_W + 300] == 200 && key[100 * TC_PICTURE_W + 389] == 0 && key[100 * TC_PICTURE_W + 751] == 200,
          "quaf key %d %d %d", key[100 * TC_PICTURE_W + 300], key[100 * TC_PICTURE_W + 389], key[100 * TC_PICTURE_W + 751]);
    free(hdr); free(has); free(px); free(d); free(src); free(out); free(key);
}

static void shifted_map_moves_the_picture(void) {
    tc_header *hdr = calloc(TC_FIELD_LINES, sizeof *hdr); uint8_t *has = calloc(TC_FIELD_LINES, 1);
    tc_rgba *px = calloc((size_t)TC_FIELD_LINES * TC_LINE_PIXELS, sizeof(tc_rgba));
    make_field(hdr, has, px, 10, 20);   /* Q(c) = c + 10 : source 40 samples to the right ; L + 20 : 40 rows down */
    tc_dve *d = calloc(1, sizeof *d);
    tc_dve_read_field(d, TC_4000, hdr, has, px);
    CHECK(d->rows[0] == 40, "row 0 -> source row 40 (got %d)", d->rows[0]);
    tc_rgba *src = malloc(sizeof(tc_rgba) * TC_PICTURE_W * TC_PICTURE_H), *out = malloc(sizeof(tc_rgba) * TC_PICTURE_W * TC_PICTURE_H);
    for (int y = 0; y < TC_PICTURE_H; y++) for (int x = 0; x < TC_PICTURE_W; x++) src[y * TC_PICTURE_W + x] = tc_rgba_make((uint8_t)(x & 255), (uint8_t)(x >> 8), (uint8_t)(y & 255));
    tc_dve_apply(d, src, TC_PICTURE_H, out);
    tc_rgba got = out[10 * TC_PICTURE_W + 100], want = src[50 * TC_PICTURE_W + 140];
    CHECK(got == want, "pixel (100,10) shows source (140,50): %08X vs %08X", got, want);
    CHECK(d->rows[470] == -1 || d->rows[470] >= TC_PICTURE_H, "rows below the picture map past it (row 470 -> %d)", d->rows[470]);
    free(hdr); free(has); free(px); free(d); free(src); free(out);
}

static void colour_and_black_quads(void) {
    tc_header *hdr = calloc(TC_FIELD_LINES, sizeof *hdr); uint8_t *has = calloc(TC_FIELD_LINES, 1);
    tc_rgba *px = calloc((size_t)TC_FIELD_LINES * TC_LINE_PIXELS, sizeof(tc_rgba));
    make_field(hdr, has, px, 0, 0);
    /* card quad 10 = $E9 (white), quad 11 = $F0 (black) on every line */
    for (int vpos = AMIGA_LINE0; vpos < AMIGA_LINE0 + 241; vpos++) { put_quad(px + (size_t)vpos * TC_LINE_PIXELS, 10, 0xE9); put_quad(px + (size_t)vpos * TC_LINE_PIXELS, 11, 0xF0); }
    tc_dve *d = calloc(1, sizeof *d);
    tc_dve_read_field(d, TC_4000, hdr, has, px);
    tc_rgba *src = calloc((size_t)TC_PICTURE_W * TC_PICTURE_H, sizeof(tc_rgba)), *out = malloc(sizeof(tc_rgba) * TC_PICTURE_W * TC_PICTURE_H);
    for (size_t i = 0; i < (size_t)TC_PICTURE_W * TC_PICTURE_H; i++) src[i] = tc_rgba_make(100, 100, 100);
    tc_dve_apply(d, src, TC_PICTURE_H, out);
    tc_rgba w = out[20 * TC_PICTURE_W + (10 * 4 - TC_PICTURE_X0)], k = out[20 * TC_PICTURE_W + (11 * 4 - TC_PICTURE_X0)];
    CHECK(tc_rgba_r(w) == 255 && tc_rgba_g(w) == 255 && tc_rgba_b(w) == 255, "colour quad $E9 is white: %08X", w);
    CHECK((k & 0x00FFFFFF) == 0, "quad $F0 is black: %08X", k);
    free(hdr); free(has); free(px); free(d); free(src); free(out);
}

int main(void) {
    identity_map_reproduces_the_picture();
    shifted_map_moves_the_picture();
    colour_and_black_quads();
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("tc_dve: all tests passed\n");
    return 0;
}
