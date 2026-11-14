/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Unit tests for tc_composite, transcribed from Copperline's composite.rs tests. */
#include "../tc_composite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int absdiff(int a, int b) { return a > b ? a - b : b - a; }

static void a_single_copy_decodes_flat_colour(void) {
    tc_rgba colours[] = { tc_rgba_make(191, 191, 0), tc_rgba_make(0, 191, 191), tc_rgba_make(191, 0, 0), tc_rgba_make(128, 128, 128) };
    for (int k = 0; k < 4; k++) {
        tc_rgba line[64]; uint8_t n[64], c[64]; tc_rgba out[64];
        for (int p = 0; p < 64; p++) line[p] = colours[k];
        tc_encode_line(line, 64, 7, n, c);
        tc_decode_single(n, 64, tc_line_phase_positive(7), out);
        for (int p = 8; p < 56; p++) {
            CHECK(absdiff(tc_rgba_r(out[p]), tc_rgba_r(colours[k])) <= 3, "R %d vs %d at %d", tc_rgba_r(out[p]), tc_rgba_r(colours[k]), p);
            CHECK(absdiff(tc_rgba_g(out[p]), tc_rgba_g(colours[k])) <= 3, "G at %d", p);
            CHECK(absdiff(tc_rgba_b(out[p]), tc_rgba_b(colours[k])) <= 3, "B at %d", p);
        }
        tc_decode_single(c, 64, !tc_line_phase_positive(7), out);
        CHECK(absdiff(tc_rgba_r(out[20]), tc_rgba_r(colours[k])) <= 3, "complemented R");
    }
}

static void encodes_like_the_colorbars_framestore(void) {
    tc_rgba line[4] = { tc_rgba_make(191, 191, 0), tc_rgba_make(191, 191, 0), tc_rgba_make(191, 191, 0), tc_rgba_make(191, 191, 0) };
    uint8_t n[4], c[4];
    tc_encode_line(line, 4, 10, n, c);
    const uint8_t want[4] = { 188, 126, 125, 187 };
    for (int p = 0; p < 4; p++) CHECK(absdiff(n[p], want[p]) <= 2, "yellow sample %d: %d vs %d", p, n[p], want[p]);
    CHECK(c[0] == n[2] && c[1] == n[3] && c[2] == n[0] && c[3] == n[1], "complement is the half-cycle shift");
    uint8_t n11[4], c11[4];
    tc_encode_line(line, 4, 11, n11, c11);
    CHECK(memcmp(n11, c, 4) == 0, "next line inverts the subcarrier");
    tc_rgba black[4] = { tc_rgba_make(0, 0, 0), tc_rgba_make(0, 0, 0), tc_rgba_make(0, 0, 0), tc_rgba_make(0, 0, 0) };
    tc_rgba white[4] = { tc_rgba_make(255, 255, 255), tc_rgba_make(255, 255, 255), tc_rgba_make(255, 255, 255), tc_rgba_make(255, 255, 255) };
    uint8_t b[4], bc[4];
    tc_encode_line(black, 4, 0, b, bc);
    for (int p = 0; p < 4; p++) CHECK(b[p] == 70, "black = 70, got %d", b[p]);
    tc_encode_line(white, 4, 0, b, bc);
    for (int p = 0; p < 4; p++) CHECK(b[p] == 200, "white = 200, got %d", b[p]);
}

static void decode_inverts_encode(void) {
    struct { size_t line; tc_rgba colour; } cases[] = {
        { 10, tc_rgba_make(191, 191, 0) }, { 11, tc_rgba_make(0, 191, 191) }, { 400, tc_rgba_make(191, 0, 191) }, { 3, tc_rgba_make(30, 60, 200) } };
    for (int k = 0; k < 4; k++) {
        tc_rgba px[16]; uint8_t n[16], c[16]; tc_rgba out[16];
        for (int p = 0; p < 16; p++) px[p] = cases[k].colour;
        tc_encode_line(px, 16, cases[k].line, n, c);
        tc_decode_line(n, c, 16, cases[k].line, out);
        for (int p = 4; p < 12; p++) {
            CHECK(absdiff(tc_rgba_r(out[p]), tc_rgba_r(cases[k].colour)) <= 6, "case %d R %08X vs %08X", k, out[p], cases[k].colour);
            CHECK(absdiff(tc_rgba_g(out[p]), tc_rgba_g(cases[k].colour)) <= 6, "case %d G", k);
            CHECK(absdiff(tc_rgba_b(out[p]), tc_rgba_b(cases[k].colour)) <= 6, "case %d B", k);
        }
    }
}

int main(void) {
    a_single_copy_decodes_flat_colour();
    encodes_like_the_colorbars_framestore();
    decode_inverts_encode();
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("tc_composite: all tests passed\n");
    return 0;
}
