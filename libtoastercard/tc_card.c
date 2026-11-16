/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — the card (see tc_card.h).
 *
 * Registers, framestore writes, live recording with automatic bank select, read-request
 * counting, and frame composition: the muxes (inputs, framestore playback with or without the
 * DVE address map, matte/Amiga encoder, MONO), the fader (flat CD, luma key, Amiga per-pixel
 * key modes Dib/Dibgr/PixelSw, DVE quad keys QUAF/TRANSQUAD), latch wipes (bus at 7 with WIPE:
 * a source per pixel from the Amiga picture) and the USERON interface overlay on Preview.
 */
#include "tc_card.h"
#include "tc_dve.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define SOFT_KEY 12.0f

struct tc_card {
    tc_generation gen;
    tc_regs regs;
    tc_framestore *fs;
    const tc_rgba *inputs[TC_INPUTS];
    /* this field */
    tc_rgba *field_px;                      /* TC_FIELD_LINES x TC_LINE_PIXELS */
    tc_header field_hdr[TC_FIELD_LINES];
    uint8_t field_has[TC_FIELD_LINES];
    int odd_field;
    uint32_t record_lines;
    uint64_t abse_fields;
    int active;
    int preview_overlay;
    int live;
    int live_input;                         /* the input being digitised, -1 = none (for the shares) */
    int rec_bank, rec_bank_prev;            /* the bank digitised into this field and the field before, -1 = none */
    float shares[TC_INPUTS];                /* tc_card_program_shares */
    int dve_on;
    tc_dve *dve;
    /* grabs waiting to be encoded into a bank, and decoded bank caches (picture + rows below) */
    tc_rgba *pending[TC_BANKS]; int has_pending[TC_BANKS];
    int live_record;                                   /* record ABSE (live) fields: see tc_card_set_live_record */
    tc_rgba *decoded[TC_BANKS]; int decoded_rows[TC_BANKS];
    /* outputs and scratch */
    tc_rgba *program, *preview, *last_program, *a, *b, *src, *src2;
    uint8_t *key;
    int8_t *codes;                          /* latch codes per picture pixel, -1 = none yet */
    uint32_t noise;
    tc_stats stats;
};

static tc_rgba *pic_alloc(size_t rows) { return (tc_rgba *)calloc((size_t)TC_PICTURE_W * rows, sizeof(tc_rgba)); }
static tc_rgba black(void) { return 0xFF000000u; }
static void copy_pic(tc_rgba *dst, const tc_rgba *src) { memcpy(dst, src, sizeof(tc_rgba) * TC_PICTURE_PIXELS); }
static int read_bank(const tc_card *c);
static void fill(tc_rgba *out, tc_rgba v) { for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) out[i] = v; }

tc_card *tc_card_create(tc_generation gen) {
    tc_card *c = (tc_card *)calloc(1, sizeof *c);
    c->gen = gen;
    tc_regs_init(&c->regs);
    c->fs = (tc_framestore *)calloc(1, sizeof *c->fs);
    c->field_px = (tc_rgba *)calloc((size_t)TC_FIELD_LINES * TC_LINE_PIXELS, sizeof(tc_rgba));
    c->dve = (tc_dve *)calloc(1, sizeof *c->dve);
    for (int k = 0; k < TC_BANKS; k++) { c->pending[k] = pic_alloc(TC_PICTURE_H); c->decoded[k] = pic_alloc(TC_DVE_SOURCE_ROWS); }
    c->program = pic_alloc(TC_PICTURE_H); c->preview = pic_alloc(TC_PICTURE_H); c->last_program = pic_alloc(TC_PICTURE_H);
    c->a = pic_alloc(TC_PICTURE_H); c->b = pic_alloc(TC_PICTURE_H); c->src = pic_alloc(TC_PICTURE_H); c->src2 = pic_alloc(TC_PICTURE_H);
    c->key = (uint8_t *)calloc(TC_PICTURE_PIXELS, 1);
    c->codes = (int8_t *)calloc(TC_PICTURE_PIXELS, 1);
    c->live_input = c->rec_bank = c->rec_bank_prev = -1;
    c->live_record = 1;
    c->noise = 0x12345678u;   /* the fork's seed, so snow is bit-identical */
    fill(c->program, black()); fill(c->preview, black()); fill(c->last_program, black());
    return c;
}

void tc_card_destroy(tc_card *c) {
    if (!c) return;
    free(c->fs); free(c->field_px); free(c->dve);
    for (int k = 0; k < TC_BANKS; k++) { free(c->pending[k]); free(c->decoded[k]); }
    free(c->program); free(c->preview); free(c->last_program); free(c->a); free(c->b); free(c->src); free(c->src2);
    free(c->key); free(c->codes);
    free(c);
}

void tc_card_set_preview_overlay(tc_card *c, int on) { c->preview_overlay = on != 0; }

void tc_card_set_input(tc_card *c, int n, const tc_rgba *picture) { if (n >= 0 && n < TC_INPUTS) c->inputs[n] = picture; }
const tc_rgba *tc_card_program(const tc_card *c) { return c->program; }
const tc_rgba *tc_card_preview(const tc_card *c) { return c->preview; }
const tc_regs *tc_card_regs(const tc_card *c) { return &c->regs; }
tc_stats tc_card_stats(const tc_card *c) { return c->stats; }
void tc_card_debug_state(const tc_card *c, int *live, int *live_input, int *rec_bank_prev) { *live = c->live; *live_input = c->live_input; *rec_bank_prev = c->rec_bank_prev; }

static void settle(tc_card *c, int bank);
int tc_card_port_byte(tc_card *c, tc_header h, const uint8_t *lines, int card_pixel) {
    tc_line_info info; tc_header_kind(h, &info);
    if (info.kind != TC_LINE_READ || info.line < 0 || info.line >= TC_LINES || card_pixel < 0) return -1;
    int quad = card_pixel / 4; if (quad * 4 + 3 >= TC_LINE_PIXELS) return -1;
    uint8_t hi = 0, lo = 0;                           /* the quad's label: I line = high nibble, B line = low, bit 15 first */
    for (int j = 0; j < 4; j++) { uint8_t v = lines[quad * 4 + j]; hi |= (uint8_t)(((v >> 3) & 1) << (3 - j)); lo |= (uint8_t)(((v >> 2) & 1) << (3 - j)); }
    int p = ((hi << 4) | lo) * 4 + info.pixel;
    settle(c, read_bank(c)); const tc_framestore *fs = c->fs;    /* a read: the decoded picture stays valid */
    uint8_t byte = p < TC_LINE_PIXELS ? fs->data[read_bank(c)][info.complemented ? 1 : 0][info.line][p] : 0;
    c->stats.port_bytes++;
    return byte;
}

/* ---- banks ---------------------------------------------------------------------------------- */

static int write_bank(const tc_card *c) { return tc_obr(&c->regs) ? 1 : 0; }
static int read_bank(const tc_card *c) { return tc_obr(&c->regs) ? 0 : 1; }
/* The 4000 card records into bank OBR; the original card into the play bank. */
static int record_bank(const tc_card *c) { return c->gen == TC_ORIGINAL ? read_bank(c) : write_bank(c); }

static void invalidate(tc_card *c, int bank) { c->decoded_rows[bank & 1] = 0; }

/* Encode a waiting grab into its bank before the bank is read or written. */
static void settle(tc_card *c, int bank) {
    bank &= 1;
    if (c->has_pending[bank]) {
        tc_fs_grab(c->fs, bank, c->pending[bank]);
        c->has_pending[bank] = 0;
        invalidate(c, bank);
    }
}

/* The caller may write into the banks (a framestore file load), so the decoded pictures are dropped too. */
tc_framestore *tc_card_banks(tc_card *c) { settle(c, 0); settle(c, 1); invalidate(c, 0); invalidate(c, 1); return c->fs; }
void tc_card_settle(tc_card *c) { settle(c, 0); settle(c, 1); }
void tc_card_set_live_record(tc_card *c, int on) { c->live_record = on != 0; }
const tc_framestore *tc_card_banks_raw(const tc_card *c) { return c->fs; }

/* The decoded bank: `rows` picture rows (480, or every row to the end of the bank for a DVE). */
static const tc_rgba *bank_picture(tc_card *c, int bank, int rows) {
    bank &= 1;
    settle(c, bank);
    if (c->decoded_rows[bank] < rows) {
        tc_fs_picture(c->fs, bank, rows, c->decoded[bank]);
        c->decoded_rows[bank] = rows;
    }
    return c->decoded[bank];
}

/* ---- lines ---------------------------------------------------------------------------------- */

void tc_card_line(tc_card *c, int vpos, tc_header h, const tc_rgba *pixels) {
    if (vpos >= 0 && vpos < TC_FIELD_LINES) {
        memcpy(c->field_px + (size_t)vpos * TC_LINE_PIXELS, pixels, sizeof(tc_rgba) * TC_LINE_PIXELS);
        c->field_hdr[vpos] = h; c->field_has[vpos] = 1;
    }
    tc_line_info k; tc_header_kind(h, &k);
    switch (k.kind) {
        case TC_LINE_ELH:
            c->active = 1;
            tc_regs_latch(&c->regs, k.index, h);
            c->stats.elh_lines++;
            break;
        case TC_LINE_WRITE:
            if (!c->active) break;
            if (tc_write_mode(&c->regs)) {
                uint8_t nib[TC_LINE_PIXELS];
                for (int p = 0; p < TC_LINE_PIXELS; p++) nib[p] = tc_lines_of(c->gen, pixels[p]);
                int bank = write_bank(c);
                settle(c, bank);
                tc_fs_write_line(c->fs, bank, k.complemented, k.line, k.high_nibble, tc_lust(&c->regs), nib, TC_LINE_PIXELS);
                invalidate(c, bank);
                c->stats.write_lines++;
            } else {
                c->record_lines++;
            }
            break;
        case TC_LINE_READ:
            if (c->active) c->stats.read_requests++;
            break;
        default: break;
    }
}

/* ---- the Amiga picture ----------------------------------------------------------------------- */

static void input_into(const tc_card *c, int n, tc_rgba *out) {
    if (n >= 0 && n < TC_INPUTS && c->inputs[n]) copy_pic(out, c->inputs[n]);
    else fill(out, black());
}

/* The Amiga pixels over picture row y: the line whose header addresses the picture line,
 * picture column 0 first (NULL where the field has no such line). */
static const tc_rgba *amiga_row(const tc_card *c, int y) {
    int vpos = TC_AMIGA_LINE0 + ((y + TC_PICTURE_LINE0) >> 1);
    if (vpos < 0 || vpos >= TC_FIELD_LINES || !c->field_has[vpos]) return NULL;
    return c->field_px + (size_t)vpos * TC_LINE_PIXELS + TC_PICTURE_X0;
}

static tc_rgba visible_colour(tc_rgba px) {
    uint8_t r = tc_rgba_r(px), g = tc_rgba_g(px), b = tc_rgba_b(px);
    r = (uint8_t)((r & 0xF0) | (r >> 4)); g = (uint8_t)((g & 0xF0) | (g >> 4)); b = (uint8_t)((b & 0xF0) | (b >> 4));
    return tc_rgba_make(r, g, b);
}

static void amiga_picture(const tc_card *c, tc_rgba *out) {
    for (int y = 0; y < TC_PICTURE_H; y++) {
        const tc_rgba *row = amiga_row(c, y);
        tc_rgba *line = out + (size_t)y * TC_PICTURE_W;
        if (!row) { for (int x = 0; x < TC_PICTURE_W; x++) line[x] = black(); continue; }
        for (int x = 0; x < TC_PICTURE_W; x++) line[x] = visible_colour(row[x]);
    }
}

/* Latch effect codes: a pixel whose colour carries the genlock T bit (alpha 0) sets the source
 * from its low bits (b2 + 2*r2 + 4*r1, LatchLUT); on the original card the R line marks a
 * latching pixel and G, B, I carry the code. Other pixels keep the line's last code. */
static void latch_codes(tc_card *c) {
    memset(c->codes, -1, TC_PICTURE_PIXELS);
    for (int y = 0; y < TC_PICTURE_H; y++) {
        const tc_rgba *row = amiga_row(c, y);
        if (!row) continue;
        int8_t *line = c->codes + (size_t)y * TC_PICTURE_W;
        int held = -1;
        for (int x = 0; x < TC_PICTURE_W; x++) {
            tc_rgba px = row[x];
            if (c->gen == TC_ORIGINAL) {
                uint8_t v = tc_lines_of(TC_ORIGINAL, px);
                if (v & 1) held = (v >> 1) & 7;
            } else if ((px >> 24) == 0) {
                uint8_t r = tc_rgba_r(px), b = tc_rgba_b(px);
                held = ((b >> 2) & 1) | (((r >> 2) & 1) << 1) | (((r >> 1) & 1) << 2);
            }
            line[x] = (int8_t)held;
        }
    }
}

static void overlay_interface(const tc_card *c, tc_rgba *out) {
    for (int y = 0; y < TC_PICTURE_H; y++) {
        const tc_rgba *row = amiga_row(c, y);
        if (!row) continue;
        tc_rgba *line = out + (size_t)y * TC_PICTURE_W;
        for (int x = 0; x < TC_PICTURE_W; x++)
            if (tc_lines_key_of(c->gen, row[x]) & 3) line[x] = visible_colour(row[x]);
    }
}

/* ---- sources -------------------------------------------------------------------------------- */

static tc_rgba matte_colour(uint8_t ma, uint8_t mb, uint8_t mp) {
    if (ma == 0 && mb == 0 && mp == 0) return tc_rgba_make(0, 0, 0);
    if (ma == 0xB && mb == 0xB && mp == 0) return tc_rgba_make(191, 191, 191);
    if (ma == 0xF && mb == 0xF && (mp == 0xF || mp == 0)) return tc_rgba_make(255, 255, 255);
    if (ma == 9 && mb == 0 && mp == 6) return tc_rgba_make(191, 0, 0);
    if (ma == 0 && mb == 0xB && mp == 0xA) return tc_rgba_make(0, 191, 0);
    if (ma == 0 && mb == 7 && mp == 1) return tc_rgba_make(0, 0, 191);
    if (ma == 0xD && mb == 5 && mp == 1) return tc_rgba_make(191, 191, 0);
    if (ma == 9 && mb == 0 && mp == 0xA) return tc_rgba_make(191, 0, 191);
    if (ma == 2 && mb == 0xD && mp == 6) return tc_rgba_make(0, 191, 191);
    float y = ((float)ma + (float)mb) / 30.0f;
    float cc = fabsf((float)ma - (float)mb) / 30.0f;
    float hue = (float)mp * 11.25f - 48.0f;
    if (ma < mb) hue += 180.0f;
    float rad = hue * (3.14159265358979f / 180.0f);   /* as Rust's to_radians: hue * (PI / 180) */
    float i = cc * cosf(rad), q = cc * sinf(rad);
    float r = y + 0.956f * i + 0.621f * q, g = y - 0.272f * i - 0.647f * q, b = y - 1.106f * i + 1.703f * q;
#define C8(v) ((uint8_t)(roundf(((v) < 0 ? 0 : (v) > 1 ? 1 : (v)) * 255.0f)))
    return tc_rgba_make(C8(r), C8(g), C8(b));
#undef C8
}

static void snow(tc_card *c, tc_rgba *out) {
    uint32_t x = c->noise;
    for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        uint8_t v = (uint8_t)(x >> 24);
        out[i] = tc_rgba_make(v, v, v);
    }
    c->noise = x;
}

static float luma(tc_rgba px) { return 0.299f * tc_rgba_r(px) + 0.587f * tc_rgba_g(px) + 0.114f * tc_rgba_b(px); }

static void to_mono(tc_rgba *pic) {
    for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) {
        float y = roundf(luma(pic[i])); if (y < 0) y = 0; if (y > 255) y = 255;
        uint8_t v = (uint8_t)y; pic[i] = tc_rgba_make(v, v, v);
    }
}

typedef enum { ROLE_FADER, ROLE_PREVIEW, ROLE_KEY, ROLE_IS } role_t;

/* Framestore playback of a bank: live, bank 0 passes the IS input through; `mapped` applies the
 * DVE address map when a digital effect is on. */
static void dac_picture(tc_card *c, int bank, int mapped, tc_rgba *out) {
    if (bank == 0 && c->live) {
        tc_mux is = tc_is(&c->regs);
        if (is <= TC_MUX_VID3) {
            if (mapped && c->dve_on) {
                input_into(c, (int)is, c->src2);
                tc_dve_apply(c->dve, c->src2, TC_PICTURE_H, out);
            } else {
                input_into(c, (int)is, out);
            }
            return;
        }
    }
    if (mapped && c->dve_on) {
        int rows = tc_dve_reaches_below(c->dve) ? TC_DVE_SOURCE_ROWS : TC_PICTURE_H;
        const tc_rgba *pic = bank_picture(c, bank, rows);
        tc_dve_apply(c->dve, pic, rows, out);
    } else {
        copy_pic(out, bank_picture(c, bank, TC_PICTURE_H));
    }
}

static void source_picture(tc_card *c, tc_mux mux, role_t role, tc_rgba *out) {
    switch (mux) {
        case TC_MUX_VID0: case TC_MUX_VID1: case TC_MUX_VID2: case TC_MUX_VID3:
            input_into(c, (int)mux, out); return;
        case TC_MUX_DAC0:
            if (role == ROLE_IS) { copy_pic(out, c->last_program); return; }
            dac_picture(c, 0, 1, out); return;
        case TC_MUX_DAC1:
            if (role == ROLE_IS) { dac_picture(c, 0, 0, out); return; }
            dac_picture(c, 1, 1, out); return;
        case TC_MUX_ENCODER:
            if (tc_matte(&c->regs)) {
                uint8_t ma, mb, mp; tc_matte_code(&c->regs, &ma, &mb, &mp);
                if (tc_snow(&c->regs)) snow(c, out); else fill(out, matte_colour(ma, mb, mp));
            } else {
                amiga_picture(c, out);
            }
            return;
        default: /* TC_MUX_SEVEN */
            if (role == ROLE_FADER || role == ROLE_IS) {
                tc_mux lk = tc_lk(&c->regs);
                if (lk == TC_MUX_SEVEN) { fill(out, black()); return; }
                source_picture(c, lk, ROLE_KEY, out);
                to_mono(out);
            } else {
                fill(out, black());
            }
            return;
    }
}

/* What a fader bus carries: its mux position, or with its WIPE bit and position 7, a source per
 * pixel chosen by the Amiga picture's latch codes. */
static void bus_picture(tc_card *c, tc_mux mux, int latched, tc_rgba *out) {
    if (!(latched && mux == TC_MUX_SEVEN)) { source_picture(c, mux, ROLE_FADER, out); return; }
    latch_codes(c);
    int present[8] = { 0 };
    for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) present[c->codes[i] < 0 ? 7 : c->codes[i]] = 1;
    for (int code = 0; code < 8; code++) {
        if (!present[code]) continue;
        source_picture(c, (tc_mux)code, ROLE_FADER, c->src);
        for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) {
            int k = c->codes[i] < 0 ? 7 : c->codes[i];
            if (k == code) out[i] = c->src[i];
        }
    }
}

/* The fraction of a fader bus's pixels from each mux position (latch mode: by the latch codes). */
static void bus_shares(const tc_card *c, tc_mux mux, int latched, float w[8]) {
    memset(w, 0, 8 * sizeof *w);
    if (!(latched && mux == TC_MUX_SEVEN)) { w[mux] = 1.0f; return; }
    unsigned n[8] = { 0 };
    for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) n[c->codes[i] < 0 ? 7 : c->codes[i]]++;
    for (int k = 0; k < 8; k++) w[k] = (float)n[k] / (float)TC_PICTURE_PIXELS;
}
/* Program's share per input from the two buses' shares and the B bus's share of the mix. A framestore bank
 * counts as the input being digitised when it shows that input live: bank 0 passed through, or the bank
 * that was grabbed in the field before (continuous digitising); a bank grabbed once is a still. */
static void program_shares(tc_card *c, const float wa[8], const float wb[8], float fb) {
    for (int k = 0; k < TC_INPUTS; k++) c->shares[k] = (1.0f - fb) * wa[k] + fb * wb[k];
    if (c->live_input < 0) return;
    for (int bank = 0; bank < 2; bank++) {
        if (!((bank == 0 && c->live) || bank == c->rec_bank_prev)) continue;
        c->shares[c->live_input] += (1.0f - fb) * wa[TC_MUX_DAC0 + bank] + fb * wb[TC_MUX_DAC0 + bank];
    }
}
void tc_card_program_shares(const tc_card *c, float shares[TC_INPUTS]) { memcpy(shares, c->shares, sizeof c->shares); }

/* ---- fader ---------------------------------------------------------------------------------- */

static tc_rgba blend(tc_rgba pa, tc_rgba pb, uint8_t k) {
    if (k == 0) return pa;
    if (k == 255) return pb;
    uint32_t kk = k, nk = 255u - k;
#define LANES(x) ((((x) + 0x00800080u) + ((((x) + 0x00800080u) >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu
    uint32_t rb = LANES((pa & 0x00FF00FFu) * nk + (pb & 0x00FF00FFu) * kk);
    uint32_t g = LANES(((pa >> 8) & 0xFFu) * nk + ((pb >> 8) & 0xFFu) * kk);
#undef LANES
    return rb | (g << 8) | 0xFF000000u;
}

static void luma_key(tc_card *c, const tc_rgba *src, uint8_t clip, int key_black) {
    float fclip = (float)clip;
    for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) {
        float d = key_black ? luma(src[i]) - fclip : fclip - luma(src[i]);
        float v = d / SOFT_KEY + 0.5f; if (v < 0) v = 0; if (v > 1) v = 1;
        c->key[i] = (uint8_t)roundf(v * 255.0f);
    }
}

/* A per-pixel fader mix from the Amiga's control bits (the card's four lines). */
static void amiga_key(tc_card *c, tc_cds mode, uint8_t cd) {
    memset(c->key, 0, TC_PICTURE_PIXELS);
    for (int y = 0; y < TC_PICTURE_H; y++) {
        const tc_rgba *row = amiga_row(c, y);
        if (!row) continue;
        uint8_t *line = c->key + (size_t)y * TC_PICTURE_W;
        for (int x = 0; x < TC_PICTURE_W; x++) {
            tc_rgba px = row[x];
            uint8_t lines = tc_lines_key_of(c->gen, px);
            uint32_t k;
            switch (mode) {
                case TC_CDS_DIB: k = (uint32_t)((lines >> 2) & 3) * 255u / 3u; break;        /* B and I lines */
                case TC_CDS_DIBGR: k = (uint32_t)lines * cd / 15u; break;                     /* all four, scaled by CD */
                case TC_CDS_PIXELSW: k = (px >> 24) == 0 ? 0 : cd; break;                      /* genlock transparency */
                default: k = cd; break;
            }
            line[x] = (uint8_t)(k > 255 ? 255 : k);
        }
    }
}

/* ---- field end / frame ---------------------------------------------------------------------- */

static void record_input(tc_card *c) {
    tc_mux is = tc_is(&c->regs);
    int bank = record_bank(c);
    /* ABSE: four fields into one bank, four into the other (both cards: the 2.0 manual, Freeze, "grabs eight
       consecutive fields ... storing four in DV1 and four in DV2"; the 4.x source, CookFreeze, "flood both banks"). */
    if (tc_abse(&c->regs)) {
        c->abse_fields++;
        if ((c->abse_fields / 4) & 1) bank ^= 1;
    } else {
        c->abse_fields = 0;
    }
    source_picture(c, is, ROLE_IS, c->pending[bank]);
    c->has_pending[bank] = 1; c->rec_bank = bank;
    invalidate(c, bank);
    c->stats.record_fields++;
}

static void produce_outputs(tc_card *c) {
    tc_mux am = tc_am(&c->regs), bm = tc_bm(&c->regs), pv = tc_pv(&c->regs);
    int amwipe = tc_amwipe(&c->regs), bmwipe = tc_bmwipe(&c->regs);
    c->dve_on = !tc_linp(&c->regs) && !tc_lut(&c->regs);
    if (c->dve_on) tc_dve_read_field(c->dve, c->gen, c->field_hdr, c->field_has, c->field_px);
    bus_picture(c, am, amwipe, c->a);
    float wa[8], wb[8] = { 0 }, fb = 0.0f;
    bus_shares(c, am, amwipe, wa);
    if (bm == am && bmwipe == amwipe) {
        copy_pic(c->program, c->a);
    } else {
        bus_picture(c, bm, bmwipe, c->b);
        bus_shares(c, bm, bmwipe, wb);
        uint8_t cd = tc_cd(&c->regs);
        tc_cds cds = tc_cds_mode(&c->regs);
        int flat = 1;
        switch (cds) {
            case TC_CDS_QUAF: case TC_CDS_TRANSQUAD:
                if (c->dve_on) { tc_dve_key(c->dve, cds == TC_CDS_TRANSQUAD, cd, c->key); flat = 0; }
                break;
            case TC_CDS_CD: case TC_CDS_RGQUAD: break;
            case TC_CDS_LUMKEY: {
                tc_mux lk = tc_lk(&c->regs);
                source_picture(c, lk, ROLE_KEY, c->src);
                luma_key(c, c->src, tc_lka(&c->regs), tc_no_key_invert(&c->regs));
                flat = 0; break;
            }
            default: amiga_key(c, cds, cd); flat = 0; break;
        }
        if (flat) {
            if (cd == 0) copy_pic(c->program, c->a);
            else if (cd == 255) copy_pic(c->program, c->b);
            else for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) c->program[i] = blend(c->a[i], c->b[i], cd);
        } else {
            for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) c->program[i] = blend(c->a[i], c->b[i], c->key[i]);
        }
        if (flat) fb = cd / 255.0f;
        else { double s = 0; for (size_t i = 0; i < TC_PICTURE_PIXELS; i++) s += c->key[i]; fb = (float)(s / (255.0 * TC_PICTURE_PIXELS)); }
    }
    program_shares(c, wa, wb, fb);
    if (pv == TC_MUX_SEVEN) copy_pic(c->preview, c->program);
    else source_picture(c, pv, ROLE_PREVIEW, c->preview);
    if (c->preview_overlay && tc_useron(&c->regs)) overlay_interface(c, c->preview);
    copy_pic(c->last_program, c->program);
    c->dve_on = 0;
    c->stats.frames++;
}

int tc_card_end_field(tc_card *c) {
    c->stats.fields++;
    int record = c->record_lines > 0;
    if (record && !c->live_record && tc_abse(&c->regs)) record = 0;   /* live digitising declined: the banks keep their stills */
    c->record_lines = 0;
    c->live = record && tc_abse(&c->regs);
    { tc_mux is = tc_is(&c->regs); c->live_input = (record || c->live) && is <= TC_MUX_VID3 ? (int)is : -1; }
    c->rec_bank_prev = c->rec_bank; c->rec_bank = -1;
    c->odd_field = !c->odd_field;
    int frame_done = !c->odd_field;
    if (frame_done && c->active) produce_outputs(c);
    if (record) record_input(c);
    memset(c->field_has, 0, sizeof c->field_has);
    return frame_done;
}
