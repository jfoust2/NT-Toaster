/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Smoke tests for tc_card: synthetic fields drive the muxes and fader. */
#include "../tc_card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static tc_header H(uint16_t r, uint16_t g, uint16_t b, uint16_t i) { tc_header h = { r, g, b, i }; return h; }

/* An extended header line: select code in R's top nibble, fields in bits 11-8 of each word. */
static void elh(tc_card *c, int vpos, tc_header h, tc_rgba *line) {
    for (int p = 0; p < TC_LINE_PIXELS; p++) line[p] = 0xFF000000u;
    tc_card_line(c, vpos, h, line);
}

static void flat(tc_rgba *pic, tc_rgba v) { for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) pic[i] = v; }

static void dissolve_between_inputs(void) {
    tc_card *c = tc_card_create(TC_4000);
    tc_rgba *in0 = malloc(sizeof(tc_rgba) * TC_PICTURE_PIXELS), *in1 = malloc(sizeof(tc_rgba) * TC_PICTURE_PIXELS);
    flat(in0, tc_rgba_make(200, 40, 40)); flat(in1, tc_rgba_make(40, 40, 200));
    tc_card_set_input(c, 0, in0); tc_card_set_input(c, 1, in1);
    tc_rgba *line = malloc(sizeof(tc_rgba) * TC_LINE_PIXELS);
    /* EH0: LINP set (linear playback), nothing else. EH1: PV = Vid1 (G bits 11-8 = 1), LK = Vid0.
       EH2: AM = Vid0 (R), IS = Vid0 (G), BM = Vid1 (B). EH4: CD = 0x80 (G=8, R=0), CDS = Cd (B = 7). */
    for (int field = 0; field < 2; field++) {
        elh(c, 10, H(0x8000, 0x0400, 0x0000, 0x0000), line);
        elh(c, 11, H(0x4000, 0x0100, 0x0000, 0x0000), line);
        elh(c, 12, H(0xA000, 0x0000, 0x0100, 0x0000), line);
        elh(c, 13, H(0x9000, 0x0800, 0x0700, 0x0000), line);
        int frame = tc_card_end_field(c);
        if (field == 1) CHECK(frame, "second field completes a frame");
    }
    const tc_rgba *prog = tc_card_program(c), *prev = tc_card_preview(c);
    tc_rgba want = 0; {
        /* (200*(255-128) + 40*128 + 127)/255 = 119.7 -> 120 ; (40*127+200*128+127)/255 = 120.6 -> 120 */
        want = tc_rgba_make(120, 40, 120);
    }
    CHECK(prog[1000] == want, "program is the 50%% mix: %08X vs %08X", prog[1000], want);
    CHECK(prev[1000] == tc_rgba_make(40, 40, 200), "preview shows input 2: %08X", prev[1000]);
    tc_stats s = tc_card_stats(c);
    CHECK(s.elh_lines == 8 && s.frames == 1, "stats elh %llu frames %llu", (unsigned long long)s.elh_lines, (unsigned long long)s.frames);
    tc_card_destroy(c); free(in0); free(in1); free(line);
}

static void matte_and_cut(void) {
    tc_card *c = tc_card_create(TC_4000);
    tc_rgba *line = malloc(sizeof(tc_rgba) * TC_LINE_PIXELS);
    /* AM = BM = ENCODER with MATTE (EH1 R bit 11), matte code red: MA=9 (G), MB=0 (B), MP=6 (R); NOSNOW (EH3 I bit 8) */
    for (int field = 0; field < 2; field++) {
        elh(c, 10, H(0x8000, 0x0400, 0x0000, 0x0000), line);
        elh(c, 11, H(0x4800, 0x0600, 0x0000, 0x0000), line);
        elh(c, 12, H(0xA600, 0x0000, 0x0600, 0x0000), line);
        elh(c, 13, H(0x6600, 0x0900, 0x0000, 0x0100), line);
        elh(c, 14, H(0x9F00, 0x0F00, 0x0700, 0x0000), line);
        tc_card_end_field(c);
    }
    CHECK(tc_card_program(c)[5] == tc_rgba_make(191, 0, 0), "program = red matte: %08X", tc_card_program(c)[5]);
    CHECK(tc_card_preview(c)[5] == tc_rgba_make(191, 0, 0), "preview (PV=ENCODER) = red matte: %08X", tc_card_preview(c)[5]);
    tc_card_destroy(c); free(line);
}

static void framestore_write_shows_on_dac(void) {
    tc_card *c = tc_card_create(TC_4000);
    tc_rgba *line = malloc(sizeof(tc_rgba) * TC_LINE_PIXELS);
    /* Write mode: EH0 WERB set (G bit 8), LINP set, OBR clear -> bank 0; LUST set (I bit 8). */
    elh(c, 10, H(0x8000, 0x0500, 0x0000, 0x0100), line);
    /* White picture: samples 200 = 0xC8 -> high nibble C, low nibble 8, both copies. Encode via the
       4000 wiring: nibble bits R=r1|r2, G=b2|g1, B=r0|b0, I=g0|b1. Build a colour per nibble value. */
    for (int fl = 1; fl <= 480; fl++) {
        int l = fl / 2, field_ii = (fl % 2 == 0);
        uint16_t g_hi = (uint16_t)(0x8000 | 0x4000 | (field_ii ? 0x1000 : 0));
        uint16_t g_lo = (uint16_t)(0x8000 | (field_ii ? 0x1000 : 0));
        uint16_t b = (uint16_t)((l & 0xF) << 12), i = (uint16_t)(((l >> 4) & 0xF) << 12);
        for (int pass = 0; pass < 4; pass++) {
            int hi = pass == 0 || pass == 2, comp = pass >= 2;
            uint8_t nib = hi ? 0xC : 0x8;
            /* colour carrying exactly that nibble: R line bit0 -> r=2, G line bit1 -> g=2, B line bit2 -> r|=1, I line bit3 -> g|=1 */
            uint8_t r = (uint8_t)(((nib & 1) ? 2 : 0) | ((nib & 4) ? 1 : 0)), g = (uint8_t)(((nib & 2) ? 2 : 0) | ((nib & 8) ? 1 : 0));
            for (int p = 0; p < TC_LINE_PIXELS; p++) line[p] = tc_rgba_make(r, g, 0);
            tc_card_line(c, 20 + fl, H(0xF000, (uint16_t)((hi ? g_hi : g_lo) | (comp ? 0x2000 : 0)), b, i), line);
        }
    }
    tc_card_end_field(c);
    tc_framestore *fs = tc_card_banks(c);
    uint8_t *row = tc_fs_line(fs, 0, 0, 240);
    CHECK(row[300] == 0xC8 && row[700] == 0xC8, "stored samples 0xC8 (got %02X %02X)", row[300], row[700]);
    /* now play bank 0 on Program: AM = BM = DAC0 (code 4), LINP set, WERB clear */
    for (int field = 0; field < 2; field++) {
        elh(c, 10, H(0x8000, 0x0400, 0x0000, 0x0000), line);
        elh(c, 12, H(0xA400, 0x0000, 0x0400, 0x0000), line);
        tc_card_end_field(c);
    }
    tc_rgba px = tc_card_program(c)[TC_PICTURE_W * 239 + 300];
    CHECK(tc_rgba_r(px) == 255 && tc_rgba_g(px) == 255 && tc_rgba_b(px) == 255, "DAC0 plays white: %08X", px);
    tc_card_destroy(c); free(line);
}

int main(void) {
    dissolve_between_inputs();
    matte_and_cut();
    framestore_write_shows_on_dac();
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("tc_card: all tests passed\n");
    return 0;
}
