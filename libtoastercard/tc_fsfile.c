/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — Toaster framestore files (see tc_fsfile.h). */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "tc_fsfile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* tuning hooks for the test tool: where the 1.0 samples sit, and whether its frames go to the copies swapped */
static int g_fs10_x = TC_FS10_X, g_fs10_swap = 0, g_fs10_dy = TC_FS10_DY;
TC_API void tc_fsfile_tune(int x, int swap, int dy) { g_fs10_x = x; g_fs10_swap = swap; g_fs10_dy = dy; }
#define ID(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

/* ByteRun1: expand `src` into `dst` (exactly `need` bytes); returns 0 or -1. */
static int unpack(const uint8_t *src, size_t n, uint8_t *dst, size_t need) {
    size_t i = 0, o = 0;
    while (o < need) {
        if (i >= n) return -1;
        int c = (int8_t)src[i++];
        if (c >= 0) { size_t k = (size_t)c + 1; if (i + k > n || o + k > need) return -1; memcpy(dst + o, src + i, k); i += k; o += k; }
        else if (c != -128) { size_t k = (size_t)(-c) + 1; if (i >= n || o + k > need) return -1; memset(dst + o, src[i++], k); o += k; }
    }
    return 0;
}

/* One plane's row `y` from the body: ILBM rows are interleaved (row: plane 0..P-1), ACBM is plane-contiguous. */
static const uint8_t *plane_row(const uint8_t *body, int acbm, int w, int h, int planes, int plane, int y) {
    size_t rb = (size_t)((w + 15) / 16) * 2;
    return acbm ? body + ((size_t)plane * h + y) * rb : body + ((size_t)y * planes + plane) * rb;
}

/* Gather group `g` of the PLTP into an 8-bit sample array w x h. */
static void gather(const uint8_t *body, int acbm, int w, int h, int planes, const uint8_t *pltp, int g, uint8_t *out) {
    memset(out, 0, (size_t)w * h);
    for (int p = 0; p < planes; p++) {
        if (pltp[2 * p] != g) continue;
        int bit = pltp[2 * p + 1];
        for (int y = 0; y < h; y++) {
            const uint8_t *row = plane_row(body, acbm, w, h, planes, p, y); uint8_t *o = out + (size_t)y * w;
            for (int x = 0; x < w; x++) if (row[x >> 3] & (0x80 >> (x & 7))) o[x] |= (uint8_t)(1 << bit);
        }
    }
}

int tc_fsfile_parse(const uint8_t *data, size_t len, tc_framestore *fs, int bank, tc_fsfile_info *info) {
    if (len < 12 || be32(data) != ID('F', 'O', 'R', 'M')) return -2;
    uint32_t type = be32(data + 8); int acbm;
    if (type == ID('I', 'L', 'B', 'M')) acbm = 0; else if (type == ID('A', 'C', 'B', 'M')) acbm = 1; else return -2;
    size_t end = 8 + be32(data + 4); if (end > len) end = len;
    int w = 0, h = 0, planes = 0, comp = 0; const uint8_t *pltp = NULL; size_t npltp = 0; const uint8_t *body = NULL; size_t nbody = 0;
    char fver[96] = { 0 }, text[80] = { 0 };
    for (size_t p = 12; p + 8 <= end;) {
        uint32_t id = be32(data + p), n = be32(data + p + 4); const uint8_t *c = data + p + 8;
        if (p + 8 + n > end) n = (uint32_t)(end - p - 8);
        if (id == ID('B', 'M', 'H', 'D') && n >= 11) { w = be16(c); h = be16(c + 2); planes = c[8]; comp = c[10]; }
        else if (id == ID('P', 'L', 'T', 'P')) { pltp = c; npltp = n; }
        else if ((id == ID('B', 'O', 'D', 'Y') && !acbm) || (id == ID('A', 'B', 'I', 'T') && acbm)) { body = c; nbody = n; }
        else if (id == ID('F', 'V', 'E', 'R')) { size_t k = n < sizeof fver - 1 ? n : sizeof fver - 1; memcpy(fver, c, k); }
        else if (id == ID('T', 'E', 'X', 'T')) { size_t k = n < sizeof text - 1 ? n : sizeof text - 1; memcpy(text, c, k); }
        p += 8 + n + (n & 1);
    }
    if (!body || !pltp || npltp < (size_t)planes * 2) return -2;
    int form;
    if (!acbm && w == TC_PICTURE_W && h == TC_PICTURE_H && planes == 16) form = TC_FSFILE_20;
    else if (acbm && w == TC_FS10_W && h == TC_FS10_FIELD_H && planes == 32) form = TC_FSFILE_10;
    else return -3;
    size_t rb = (size_t)((w + 15) / 16) * 2, need = rb * (size_t)planes * (size_t)h;
    uint8_t *raw = NULL;
    if (comp == 1 && !acbm) { raw = (uint8_t *)malloc(need); if (!raw || unpack(body, nbody, raw, need)) { free(raw); return -4; } body = raw; }
    else if (comp != 0 || nbody < need) { return -4; }
    if (info) { info->form = form; info->w = w; info->h = h; info->planes = planes; info->compressed = comp; memcpy(info->fver, fver, sizeof fver); memcpy(info->name, text, sizeof text); }
    uint8_t *g = (uint8_t *)malloc((size_t)w * h * 4);
    if (!g) { free(raw); return -4; }
    if (form == TC_FSFILE_20) {
        uint8_t *f1 = g, *f2 = g + (size_t)w * h;
        gather(body, 0, w, h, planes, pltp, 6, f1); gather(body, 0, w, h, planes, pltp, 7, f2);
        for (int y = 0; y < TC_PICTURE_H; y++) {
            memcpy(tc_fs_line(fs, bank, 0, TC_PICTURE_LINE0 + y) + TC_PICTURE_X0, f1 + (size_t)y * w, TC_PICTURE_W);
            memcpy(tc_fs_line(fs, bank, 1, TC_PICTURE_LINE0 + y) + TC_PICTURE_X0, f2 + (size_t)y * w, TC_PICTURE_W);
        }
    } else {
        uint8_t *g2 = g, *g3 = g + (size_t)w * h, *g4 = g + (size_t)w * h * 2, *g5 = g + (size_t)w * h * 3;
        gather(body, 1, w, h, planes, pltp, 2, g2); gather(body, 1, w, h, planes, pltp, 3, g3);
        gather(body, 1, w, h, planes, pltp, 4, g4); gather(body, 1, w, h, planes, pltp, 5, g5);
        for (int r = 0; r < TC_FS10_FIELD_H; r++) {              /* frame 1: group 3 on the even rows, 2 on the odd; frame 2: 5 and 4; the 482 lines start one line above the 2.0 picture */
            for (int half = 0; half < 2; half++) {
                int line = TC_PICTURE_LINE0 + 2 * r + half + g_fs10_dy; if (line < 0 || line >= TC_LINES) continue;
                const uint8_t *a = (half ? g2 : g3) + (size_t)r * w, *b = (half ? g4 : g5) + (size_t)r * w;
                uint8_t *n = tc_fs_line(fs, bank, g_fs10_swap, line) + TC_PICTURE_X0, *c = tc_fs_line(fs, bank, !g_fs10_swap, line) + TC_PICTURE_X0;
                memset(n, 60, TC_PICTURE_W); memset(c, 60, TC_PICTURE_W);   /* blanking level where the 1.0 file has no samples */
                memcpy(n + g_fs10_x, a, TC_FS10_W); memcpy(c + g_fs10_x, b, TC_FS10_W);
            }
        }
    }
    free(g); free(raw);
    return 0;
}

int tc_fsfile_load(const char *path, tc_framestore *fs, int bank, tc_fsfile_info *info) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return -1; }
    uint8_t *d = (uint8_t *)malloc((size_t)n); if (!d) { fclose(f); return -1; }
    size_t got = fread(d, 1, (size_t)n, f); fclose(f);
    int r = got == (size_t)n ? tc_fsfile_parse(d, got, fs, bank, info) : -1;
    free(d); return r;
}

/* --- writing: plane p of a group is bit (7 - p % 8); rows uncompressed */
static void chunk(uint8_t *out, size_t *o, size_t cap, uint32_t id, const void *body, size_t n) {
    if (out && *o + 8 + n + (n & 1) <= cap) { put32(out + *o, id); put32(out + *o + 4, (uint32_t)n); if (n) memcpy(out + *o + 8, body, n); if (n & 1) out[*o + 8 + n] = 0; }
    *o += 8 + n + (n & 1);
}
static void bmhd(uint8_t *b, int w, int h, int planes, int xasp, int yasp, int pw, int ph) {
    memset(b, 0, 20); put16(b, (uint16_t)w); put16(b + 2, (uint16_t)h); b[8] = (uint8_t)planes;   /* x, y, masking, compression, pad, transparent: 0 */
    b[14] = (uint8_t)xasp; b[15] = (uint8_t)yasp; put16(b + 16, (uint16_t)pw); put16(b + 18, (uint16_t)ph);
}
/* pack sample bit `bit` of a w-sample row into a plane row */
static void pack_row(const uint8_t *samples, int w, int bit, uint8_t *row) {
    size_t rb = (size_t)((w + 15) / 16) * 2; memset(row, 0, rb);
    for (int x = 0; x < w; x++) if (samples[x] & (1 << bit)) row[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
}

size_t tc_fsfile_write(uint8_t *out, size_t cap, const tc_framestore *fs, int bank, int form, const char *name) {
    size_t o = 12; uint8_t hdr[20];
    if (form == TC_FSFILE_20) {
        int w = TC_PICTURE_W, h = TC_PICTURE_H; size_t rb = (size_t)((w + 15) / 16) * 2, nbody = rb * 16 * (size_t)h;
        bmhd(hdr, w, h, 16, 10, 11, w, 0); chunk(out, &o, cap, ID('B', 'M', 'H', 'D'), hdr, 20);   /* page height 0, as the Switcher writes it */
        uint8_t pltp[32]; for (int p = 0; p < 16; p++) { pltp[2 * p] = (uint8_t)(p < 8 ? 6 : 7); pltp[2 * p + 1] = (uint8_t)(7 - p % 8); }
        chunk(out, &o, cap, ID('P', 'L', 'T', 'P'), pltp, 32);
        uint8_t *body = (uint8_t *)malloc(nbody); if (!body) return 0;
        for (int y = 0; y < h; y++) for (int p = 0; p < 16; p++) {
            const uint8_t *s = fs->data[bank & 1][p < 8 ? 0 : 1][TC_PICTURE_LINE0 + y] + TC_PICTURE_X0;
            pack_row(s, w, 7 - p % 8, body + ((size_t)y * 16 + p) * rb);
        }
        chunk(out, &o, cap, ID('B', 'O', 'D', 'Y'), body, nbody); free(body);
        if (out && cap >= 12) { put32(out, ID('F', 'O', 'R', 'M')); put32(out + 4, (uint32_t)(o - 8)); put32(out + 8, ID('I', 'L', 'B', 'M')); }
    } else {
        int w = TC_FS10_W, h = TC_FS10_FIELD_H; size_t rb = (size_t)((w + 15) / 16) * 2, nbody = rb * 32 * (size_t)h;
        bmhd(hdr, w, h, 32, 5, 11, w, 2 * h); chunk(out, &o, cap, ID('B', 'M', 'H', 'D'), hdr, 20);
        uint8_t pltp[64]; for (int p = 0; p < 32; p++) { pltp[2 * p] = (uint8_t)(2 + p / 8); pltp[2 * p + 1] = (uint8_t)(7 - p % 8); }
        chunk(out, &o, cap, ID('P', 'L', 'T', 'P'), pltp, 64);
        uint8_t text[80] = { 0 }; if (name) strncpy((char *)text, name, 79); chunk(out, &o, cap, ID('T', 'E', 'X', 'T'), text, 80);   /* the framestore's name, as 1.0 kept it */
        uint8_t *body = (uint8_t *)malloc(nbody); if (!body) return 0;
        for (int p = 0; p < 32; p++) {
            int g = 2 + p / 8, copy = g >= 4, half = (g == 2 || g == 4);      /* 2: frame 1 odd rows, 3: frame 1 even rows, 4/5: frame 2 */
            for (int r = 0; r < h; r++) {
                int line = TC_PICTURE_LINE0 + 2 * r + half + g_fs10_dy; if (line < 0 || line >= TC_LINES) line = 0;
                const uint8_t *s = fs->data[bank & 1][copy][line] + TC_PICTURE_X0 + g_fs10_x;
                pack_row(s, w, 7 - p % 8, body + ((size_t)p * h + r) * rb);
            }
        }
        chunk(out, &o, cap, ID('A', 'B', 'I', 'T'), body, nbody); free(body);
        if (out && cap >= 12) { put32(out, ID('F', 'O', 'R', 'M')); put32(out + 4, (uint32_t)(o - 8)); put32(out + 8, ID('A', 'C', 'B', 'M')); }
    }
    return o;
}

int tc_fsfile_save(const char *path, const tc_framestore *fs, int bank, int form, const char *name) {
    size_t n = tc_fsfile_write(NULL, 0, fs, bank, form, name); if (!n) return -1;
    uint8_t *d = (uint8_t *)malloc(n); if (!d) return -1;
    tc_fsfile_write(d, n, fs, bank, form, name);
    FILE *f = fopen(path, "wb"); if (!f) { free(d); return -1; }
    size_t w = fwrite(d, 1, n, f); fclose(f); free(d);
    return w == n ? 0 : -1;
}

const char *tc_fsfile_form_name(int form) { return form == TC_FSFILE_10 ? "Toaster 1.0 (ACBM 736x241)" : "Toaster 2.0 / 4000 (ILBM 752x480)"; }
