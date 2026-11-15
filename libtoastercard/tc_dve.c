/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — digital video effects (see tc_dve.h). */
#include "tc_dve.h"
#include <string.h>

#define AMIGA_LINE0 21
#define ROW_QUADS (TC_PICTURE_X0 / 4)                                   /* 3 */
#define ROW_QUADS_END ((TC_PICTURE_X0 + TC_PICTURE_W + 3) / 4)            /* 191 */

/* The card's colour quads $E8-$EF (_BCPalette): Y on the 70-200 scale, I and Q in the same units. */
static const float COLOUR_QUADS[8][3] = {
    { 71.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f }, { 157.0f, 31.0f, -30.0f }, { 138.0f, -58.0f, -20.0f },
    { 128.0f, -27.0f, -51.0f }, { 110.0f, 27.0f, 51.0f }, { 100.0f, 58.0f, 20.0f }, { 81.0f, -31.0f, 30.0f } };

static tc_rgba colour_quad(uint8_t code) {
    const float *c = COLOUR_QUADS[code - 0xE8];
    float scale = TC_WHITE - TC_BLACK;
    return tc_rgba_of_yiq((c[0] - TC_BLACK) / scale, c[1] / scale, c[2] / scale);
}

/* A quad's source number from its four pixels' B and I lines (I = high nibble, B = low, first
 * pixel most significant). */
static uint8_t warp_label(tc_generation gen, const tc_rgba *row, int quad_px) {
    uint8_t hi = 0, lo = 0;
    for (int j = 0; j < 4; j++) {
        uint8_t v = tc_lines_dve_of(gen, row[quad_px + j]);
        hi = (uint8_t)(hi | (((v >> 3) & 1) << (3 - j)));
        lo = (uint8_t)(lo | (((v >> 2) & 1) << (3 - j)));
    }
    return (uint8_t)((hi << 4) | lo);
}

void tc_dve_read_field(tc_dve *d, tc_generation gen, const tc_header *hdr, const uint8_t *has, const tc_rgba *px) {
    for (int y = 0; y < TC_PICTURE_H; y++) d->rows[y] = -1;
    memset(d->quads, TC_QUAF_BYTE, sizeof d->quads);
    int last_vpos = -1;
    for (int y = 0; y < TC_PICTURE_H; y++) {
        int fl = y + TC_PICTURE_LINE0;
        int f = fl & 1;
        int vpos = AMIGA_LINE0 + (fl >> 1);
        if (vpos < 0 || vpos >= TC_FIELD_LINES || !has[vpos]) continue;
        uint8_t *quads = d->quads + (size_t)y * TC_QUADS;
        if (last_vpos == vpos) {
            memcpy(quads, d->quads + (size_t)(y - 1) * TC_QUADS, TC_QUADS);
        } else {
            last_vpos = vpos;
            const tc_rgba *row = px + (size_t)vpos * TC_LINE_PIXELS;
            for (int c = 0; c < TC_QUADS; c++) quads[c] = warp_label(gen, row, c * 4);
        }
        tc_header h = hdr[vpos];
        int l = ((h.i >> 12) << 4) | (h.b >> 12);
        int r = 2 * l + f - TC_PICTURE_LINE0;
        d->rows[y] = (r >= 0 && r < TC_DVE_SOURCE_ROWS) ? r : -1;
    }
}

int tc_dve_reaches_below(const tc_dve *d) {
    for (int y = 0; y < TC_PICTURE_H; y++) if (d->rows[y] >= TC_PICTURE_H) return 1;
    return 0;
}

void tc_dve_apply(const tc_dve *d, const tc_rgba *src, int src_rows, tc_rgba *out) {
    tc_rgba black = 0xFF000000u;
    for (int y = 0; y < TC_PICTURE_H; y++) {
        tc_rgba *line = out + (size_t)y * TC_PICTURE_W;
        int row = d->rows[y];
        const tc_rgba *src_row = (row >= 0 && row < src_rows) ? src + (size_t)row * TC_PICTURE_W : NULL;
        const uint8_t *quads = d->quads + (size_t)y * TC_QUADS;
        for (int c = ROW_QUADS; c < ROW_QUADS_END; c++) {
            int x0 = c * 4 - TC_PICTURE_X0; if (x0 < 0) x0 = 0;
            int x1 = c * 4 + 4 - TC_PICTURE_X0; if (x1 > TC_PICTURE_W) x1 = TC_PICTURE_W;
            uint8_t q = quads[c];
            if (q <= 191) {
                /* card pixel p = x + 12 shows sample 4q + (p & 3) */
                for (int x = x0; x < x1; x++) {
                    int sample = 4 * q + ((x + TC_PICTURE_X0) & 3);
                    int sx = sample - TC_PICTURE_X0;
                    line[x] = (src_row && sx >= 0 && sx < TC_PICTURE_W) ? src_row[sx] : black;
                }
            } else if (q >= 0xE8 && q <= 0xEF) {
                tc_rgba v = colour_quad(q);
                for (int x = x0; x < x1; x++) line[x] = v;
            } else {
                for (int x = x0; x < x1; x++) line[x] = black;
            }
        }
    }
}

void tc_dve_key(const tc_dve *d, int transquad, uint8_t cd, uint8_t *key) {
    for (int y = 0; y < TC_PICTURE_H; y++) {
        const uint8_t *quads = d->quads + (size_t)y * TC_QUADS;
        uint8_t *line = key + (size_t)y * TC_PICTURE_W;
        for (int x = 0; x < TC_PICTURE_W; x++) {
            uint8_t q = quads[(x + TC_PICTURE_X0) >> 2];
            int j = (x + TC_PICTURE_X0) & 3;
            int on = transquad ? (q >= 0xF8 && ((q >> (3 - j)) & 1)) : (q != TC_QUAF_BYTE);
            line[x] = on ? cd : 0;
        }
    }
}
