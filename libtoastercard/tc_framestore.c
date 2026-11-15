/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — framestore banks (see tc_framestore.h). */
#include "tc_framestore.h"
#include <string.h>

void tc_fs_init(tc_framestore *fs) { memset(fs, 0, sizeof *fs); }

uint8_t *tc_fs_line(tc_framestore *fs, int bank, int complemented, int line) {
    return fs->data[bank & 1][complemented ? 1 : 0][((unsigned)line) % TC_LINES];
}

void tc_fs_write_line(tc_framestore *fs, int bank, int complemented, int line,
                      int high_nibble, int lust, const uint8_t *nibbles, size_t n) {
    if (line < 0 || line >= TC_LINES) return;
    uint8_t *store = tc_fs_line(fs, bank, complemented, line);
    size_t shift = lust ? 0 : TC_ZIPPER_SHIFT;
    for (size_t p = 0; p < TC_LINE_PIXELS; p++) {
        if (p < shift) continue;
        size_t src = p - shift;
        if (shift != 0 && src < TC_PICTURE_X0) continue;   /* header pixels left of the bitmap */
        if (src >= n) break;
        uint8_t v = nibbles[src] & 0xF;
        store[p] = high_nibble ? (uint8_t)((store[p] & 0x0F) | (v << 4)) : (uint8_t)((store[p] & 0xF0) | v);
    }
}

void tc_fs_grab(tc_framestore *fs, int bank, const tc_rgba *picture) {
    for (int y = 0; y < TC_PICTURE_H; y++) {
        int fl = TC_PICTURE_LINE0 + y;
        uint8_t n[TC_PICTURE_W], c[TC_PICTURE_W];
        tc_encode_line(picture + (size_t)y * TC_PICTURE_W, TC_PICTURE_W, (size_t)y, n, c);
        memcpy(tc_fs_line(fs, bank, 0, fl) + TC_PICTURE_X0, n, TC_PICTURE_W);
        memcpy(tc_fs_line(fs, bank, 1, fl) + TC_PICTURE_X0, c, TC_PICTURE_W);
    }
}

void tc_fs_picture(const tc_framestore *fs, int bank, int rows, tc_rgba *out) {
    for (int y = 0; y < rows; y++) {
        int fl = TC_PICTURE_LINE0 + y;
        if (fl >= TC_LINES) break;
        const uint8_t *n = fs->data[bank & 1][0][fl] + TC_PICTURE_X0;
        const uint8_t *c = fs->data[bank & 1][1][fl] + TC_PICTURE_X0;
        tc_decode_line(n, c, TC_PICTURE_W, (size_t)y, out + (size_t)y * TC_PICTURE_W);
    }
}
