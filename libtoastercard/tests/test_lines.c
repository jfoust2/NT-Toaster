/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Unit tests for tc_lines: palette entries observed in emulator captures. */
#include "../tc_lines.h"
#include <stdio.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void) {
    /* Original card: 2.0's latch-wipe colours $876 / $886 / $879 / $889 expanded 4->8 bits (x*17).
     * R line = r3 (latch), code = G | B<<1 | I<<2 with G=g3, B=b3, I=b0. */
    CHECK(tc_lines_of(TC_ORIGINAL, tc_rgba_make(0x88, 0x77, 0x66)) == 0x1, "$876 -> R only (got %X)", tc_lines_of(TC_ORIGINAL, tc_rgba_make(0x88, 0x77, 0x66)));
    CHECK(tc_lines_of(TC_ORIGINAL, tc_rgba_make(0x88, 0x88, 0x66)) == 0x3, "$886 -> R+G (got %X)", tc_lines_of(TC_ORIGINAL, tc_rgba_make(0x88, 0x88, 0x66)));
    CHECK(tc_lines_of(TC_ORIGINAL, tc_rgba_make(0x88, 0x77, 0x99)) == 0x1 + 0x4 + 0x8, "$879 -> R+B+I (got %X)", tc_lines_of(TC_ORIGINAL, tc_rgba_make(0x88, 0x77, 0x99)));
    CHECK(tc_lines_of(TC_ORIGINAL, tc_rgba_make(0x77, 0x77, 0x66)) == 0, "$776 -> none");
    /* 4000 card: the 3.0 write screen uses colours 0x50..0x55 in R, 0x50/0x51 in G, 0x50..0x54 in B */
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x50, 0x50, 0x50)) == 0, "grey base -> none");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x52, 0x50, 0x50)) == 0x1, "r bit1 -> R line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x54, 0x50, 0x50)) == 0x1, "r bit2 -> R line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x50, 0x52, 0x50)) == 0x2, "g bit1 -> G line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x50, 0x50, 0x54)) == 0x2, "b bit2 -> G line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x51, 0x50, 0x50)) == 0x4, "r bit0 -> B line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x50, 0x50, 0x51)) == 0x4, "b bit0 -> B line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x50, 0x51, 0x50)) == 0x8, "g bit0 -> I line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x50, 0x50, 0x52)) == 0x8, "b bit1 -> I line");
    CHECK(tc_lines_of(TC_4000, tc_rgba_make(0x55, 0x51, 0x55)) == 0xF, "all lines");
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("tc_lines: all tests passed\n");
    return 0;
}
