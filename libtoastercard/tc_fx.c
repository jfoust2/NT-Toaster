/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — effect field scripts (see tc_fx.h). */
#include "tc_fx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef TC_LZMA
#include "lzma/LzmaDec.h"                                 /* the LZMA SDK decoder (public domain), for packed scripts */
#endif

/* ------------------------------------------------------------------ a small inflate (RFC 1950/1951) */

typedef struct {
    const uint8_t *in; size_t inlen, inpos;
    uint32_t bitbuf; int bitcnt;
    uint8_t *out; size_t outcap, outpos;
    int err;
} inf_t;

static int inf_bits(inf_t *s, int n) {
    while (s->bitcnt < n) {
        if (s->inpos >= s->inlen) { s->err = 1; return 0; }
        s->bitbuf |= (uint32_t)s->in[s->inpos++] << s->bitcnt; s->bitcnt += 8;
    }
    int v = (int)(s->bitbuf & ((1u << n) - 1u));
    s->bitbuf >>= n; s->bitcnt -= n;
    return v;
}

static void inf_put(inf_t *s, uint8_t b) {
    if (s->outpos >= s->outcap) {
        size_t cap = s->outcap ? s->outcap * 2 : 1 << 16;
        uint8_t *p = (uint8_t *)realloc(s->out, cap);
        if (!p) { s->err = 1; return; }
        s->out = p; s->outcap = cap;
    }
    s->out[s->outpos++] = b;
}

typedef struct { uint16_t count[16]; uint16_t symbol[288]; } huff_t;

static void huff_build(huff_t *h, const uint8_t *len, int n) {
    uint16_t offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (uint16_t)(offs[i] + h->count[i]);
    for (int i = 0; i < n; i++) if (len[i]) h->symbol[offs[len[i]]++] = (uint16_t)i;
}

static int huff_decode(inf_t *s, const huff_t *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        code |= inf_bits(s, 1);
        if (s->err) return -1;
        int count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
    }
    s->err = 1;
    return -1;
}

static void inf_codes(inf_t *s, const huff_t *lit, const huff_t *dist) {
    static const uint16_t lbase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t lext[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t dbase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t dext[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    for (;;) {
        int sym = huff_decode(s, lit);
        if (s->err) return;
        if (sym < 256) { inf_put(s, (uint8_t)sym); }
        else if (sym == 256) return;
        else {
            sym -= 257;
            if (sym >= 29) { s->err = 1; return; }
            int len = lbase[sym] + inf_bits(s, lext[sym]);
            int ds = huff_decode(s, dist);
            if (s->err || ds >= 30) { s->err = 1; return; }
            size_t d = (size_t)dbase[ds] + (size_t)inf_bits(s, dext[ds]);
            if (d > s->outpos) { s->err = 1; return; }
            for (int k = 0; k < len; k++) { inf_put(s, s->out[s->outpos - d]); if (s->err) return; }
        }
        if (s->err) return;
    }
}

/* Inflate a zlib stream; returns a malloc'd buffer and its length, or NULL. */
uint8_t *tc_zlib_inflate(const uint8_t *in, size_t inlen, size_t *outlen) {
    inf_t s; memset(&s, 0, sizeof s);
    if (inlen < 6) return NULL;
    s.in = in + 2; s.inlen = inlen - 2;            /* skip the two-byte zlib header */
    int last;
    do {
        last = inf_bits(&s, 1);
        int type = inf_bits(&s, 2);
        if (s.err) break;
        if (type == 0) {                           /* stored */
            s.bitbuf = 0; s.bitcnt = 0;
            if (s.inpos + 4 > s.inlen) { s.err = 1; break; }
            size_t len = s.in[s.inpos] | ((size_t)s.in[s.inpos + 1] << 8);
            s.inpos += 4;
            if (s.inpos + len > s.inlen) { s.err = 1; break; }
            for (size_t k = 0; k < len && !s.err; k++) inf_put(&s, s.in[s.inpos++]);
        } else if (type == 1) {                    /* fixed codes */
            huff_t lit, dist; uint8_t l[288];
            for (int i = 0; i < 144; i++) l[i] = 8;
            for (int i = 144; i < 256; i++) l[i] = 9;
            for (int i = 256; i < 280; i++) l[i] = 7;
            for (int i = 280; i < 288; i++) l[i] = 8;
            huff_build(&lit, l, 288);
            for (int i = 0; i < 30; i++) l[i] = 5;
            huff_build(&dist, l, 30);
            inf_codes(&s, &lit, &dist);
        } else if (type == 2) {                    /* dynamic codes */
            static const uint8_t order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
            uint8_t l[320]; huff_t lencode, lit, dist;
            int nlen = inf_bits(&s, 5) + 257, ndist = inf_bits(&s, 5) + 1, ncode = inf_bits(&s, 4) + 4;
            if (s.err || nlen > 286 || ndist > 30) { s.err = 1; break; }
            memset(l, 0, sizeof l);
            for (int i = 0; i < ncode; i++) l[order[i]] = (uint8_t)inf_bits(&s, 3);
            huff_build(&lencode, l, 19);
            int idx = 0;
            memset(l, 0, sizeof l);
            while (idx < nlen + ndist && !s.err) {
                int sym = huff_decode(&s, &lencode);
                if (s.err) break;
                if (sym < 16) l[idx++] = (uint8_t)sym;
                else {
                    int rep, val = 0;
                    if (sym == 16) { if (idx == 0) { s.err = 1; break; } val = l[idx - 1]; rep = 3 + inf_bits(&s, 2); }
                    else if (sym == 17) rep = 3 + inf_bits(&s, 3);
                    else rep = 11 + inf_bits(&s, 7);
                    if (idx + rep > nlen + ndist) { s.err = 1; break; }
                    while (rep--) l[idx++] = (uint8_t)val;
                }
            }
            if (s.err) break;
            huff_build(&lit, l, nlen);
            huff_build(&dist, l + nlen, ndist);
            inf_codes(&s, &lit, &dist);
        } else s.err = 1;
    } while (!last && !s.err);
    if (s.err) { free(s.out); return NULL; }
    *outlen = s.outpos;
    return s.out;
}

/* ------------------------------------------------------------------ the script */

typedef struct { const uint8_t *hdr; const uint8_t *runs; uint32_t nruns; } fx_line;   /* hdr -> vpos + 4 header words */

struct tc_fx {
    tc_generation gen;
    int version;                    /* 2 or 3 */
    int runfmt;                     /* 0: (u16 count, u8 card code)   1: (u16 count, u32 RGBA pixel) */
    int nfields, select_fields, rec_main, rec_prev;
    char *meta;
    uint8_t *body; size_t body_len;
    uint32_t *field_first;          /* index of each field's first line in `lines` (nfields + 1 entries) */
    fx_line *lines;
    tc_rgba palette[16];            /* canonical colour of each card code for this generation */
};

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

/* Canonical colours: original card $776-style 12-bit colours; 4000 card the low AGA bits. */
static void make_palette(tc_fx *fx) {
    for (int v = 0; v < 16; v++) {
        uint8_t r, g, b;
        if (fx->gen == TC_ORIGINAL) {
            r = (v & 1) ? 0x88 : 0x77; g = (v & 2) ? 0x88 : 0x77;
            b = (uint8_t)(0x66 + ((v & 4) ? 0x22 : 0) + ((v & 8) ? 0x11 : 0));
        } else {
            r = (uint8_t)(0x60 | ((v & 1) ? 0x02 : 0)); g = (uint8_t)(0x60 | ((v & 2) ? 0x02 : 0));
            b = (uint8_t)(0x60 | ((v & 4) ? 0x01 : 0) | ((v & 8) ? 0x02 : 0));
        }
        fx->palette[v] = tc_rgba_make(r, g, b);
    }
}

/* The integer value of "key": <number or "number"> in the meta JSON, or 0. */
static int meta_int(const char *meta, const char *key) {
    char pat[40];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(meta, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == ':' || *p == '"') p++;
    return atoi(p);
}

/* Walk the body once: count the lines (fill = 0) or fill the line table and resolve references (fill = 1). */
static int index_body(tc_fx *fx, int fill) {
    size_t pos = 0; uint32_t n = 0;
    size_t rs = fx->runfmt ? 6 : 3;
    for (int k = 0; k < fx->nfields; k++) {
        if (fill) fx->field_first[k] = n;
        if (pos + 2 > fx->body_len) return -1;
        int nl = rd16(fx->body + pos); pos += 2;
        for (int j = 0; j < nl; j++) {
            if (pos + 12 > fx->body_len) return -1;
            uint32_t nr = rd16(fx->body + pos + 10);
            const uint8_t *hdr = fx->body + pos; pos += 12;
            if (fx->version >= 3 && nr >= 0xFFFE) {          /* same pixels as line j of the previous field / the one before */
                int back = nr == 0xFFFF ? 1 : 2;
                if (k - back < 0) return -1;
                if (fill) {
                    uint32_t first = fx->field_first[k - back];
                    if (first + (uint32_t)j >= fx->field_first[k - back + 1]) return -1;
                    fx->lines[n].hdr = hdr; fx->lines[n].runs = fx->lines[first + j].runs; fx->lines[n].nruns = fx->lines[first + j].nruns;
                }
            } else {
                if (pos + (size_t)nr * rs > fx->body_len) return -1;
                if (fill) { fx->lines[n].hdr = hdr; fx->lines[n].runs = fx->body + pos; fx->lines[n].nruns = nr; }
                pos += (size_t)nr * rs;
            }
            n++;
        }
    }
    if (fill) fx->field_first[fx->nfields] = n;
    return (int)n;
}

#ifdef TC_LZMA
/* A packed script (.fxz, and the web version's .lzma): u32 LE raw length | an .lzma stream (5 property bytes, 8 size
   bytes, the data) of the whole script with its body stored raw (bit 7 of the generation byte). NULL if it is not one. */
static void *lz_alloc(ISzAllocPtr p, size_t size) { (void)p; return malloc(size); }
static void lz_free(ISzAllocPtr p, void *a) { (void)p; free(a); }
static const ISzAlloc g_lzalloc = { lz_alloc, lz_free };
static uint8_t *unpack_lzma(const uint8_t *data, size_t len, size_t *outlen) {
    if (len < 4 + LZMA_PROPS_SIZE + 8 || data[4] >= 9 * 5 * 5) return NULL;    /* the first property byte is lc + lp*9 + pb*45 */
    size_t raw = (size_t)data[0] | ((size_t)data[1] << 8) | ((size_t)data[2] << 16) | ((size_t)data[3] << 24);
    if (raw < 10 || raw > ((size_t)1 << 30)) return NULL;
    uint8_t *out = (uint8_t *)malloc(raw);
    if (!out) return NULL;
    SizeT dst = raw, src = len - 4 - LZMA_PROPS_SIZE - 8; ELzmaStatus st;
    SRes r = LzmaDecode(out, &dst, data + 4 + LZMA_PROPS_SIZE + 8, &src, data + 4, LZMA_PROPS_SIZE, LZMA_FINISH_ANY, &st, &g_lzalloc);
    if (r != SZ_OK || dst != raw || (memcmp(out, "FXS2", 4) && memcmp(out, "FXS3", 4))) { free(out); return NULL; }
    *outlen = dst;
    return out;
}
#endif

tc_fx *tc_fx_load_mem(const uint8_t *data, size_t len) {
    if (len < 10) return NULL;
    int version = !memcmp(data, "FXS2", 4) ? 2 : !memcmp(data, "FXS3", 4) ? 3 : 0;
#ifdef TC_LZMA
    if (!version) {                                         /* a packed script: unpack it and load what is inside */
        size_t n; uint8_t *u = unpack_lzma(data, len, &n);
        if (!u) return NULL;
        tc_fx *fx = tc_fx_load_mem(u, n);
        free(u);
        return fx;
    }
#endif
    if (!version) return NULL;
    tc_fx *fx = (tc_fx *)calloc(1, sizeof *fx);
    if (!fx) return NULL;
    size_t at = 4;
    fx->version = version;
    int raw = data[at] & 0x80;                              /* bit 7 of the generation byte: the body is stored as it is, not deflated */
    fx->gen = (data[at++] & 0x7F) ? TC_4000 : TC_ORIGINAL;
    if (version >= 3) fx->runfmt = data[at++] ? 1 : 0;      /* FXS3 adds the run format byte */
    fx->nfields = rd16(data + at); at += 2;
    size_t ml = rd16(data + at); at += 2;
    if (at + ml > len) { free(fx); return NULL; }
    fx->meta = (char *)malloc(ml + 1);
    if (!fx->meta) { free(fx); return NULL; }
    memcpy(fx->meta, data + at, ml); fx->meta[ml] = 0; at += ml;
    fx->select_fields = meta_int(fx->meta, "select_fields");
    fx->rec_main = meta_int(fx->meta, "main"); fx->rec_prev = meta_int(fx->meta, "prev");
    if (fx->rec_main < 1 || fx->rec_main > 4) fx->rec_main = 0;
    if (fx->rec_prev < 1 || fx->rec_prev > 4) fx->rec_prev = 0;
    if (raw) { fx->body_len = len - at; fx->body = (uint8_t *)malloc(fx->body_len ? fx->body_len : 1); if (fx->body) memcpy(fx->body, data + at, fx->body_len); }
    else fx->body = tc_zlib_inflate(data + at, len - at, &fx->body_len);
    if (!fx->body) { tc_fx_free(fx); return NULL; }
    int nlines = index_body(fx, 0);
    if (nlines < 0) { tc_fx_free(fx); return NULL; }
    fx->field_first = (uint32_t *)calloc((size_t)fx->nfields + 1, sizeof(uint32_t));
    fx->lines = (fx_line *)calloc((size_t)nlines + 1, sizeof(fx_line));
    if (!fx->field_first || !fx->lines || index_body(fx, 1) < 0) { tc_fx_free(fx); return NULL; }
    if (fx->select_fields < 0 || fx->select_fields > fx->nfields) fx->select_fields = 0;
    make_palette(fx);
    return fx;
}

tc_fx *tc_fx_load_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = n > 0 ? (uint8_t *)malloc((size_t)n) : NULL;
    tc_fx *fx = NULL;
    if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n) fx = tc_fx_load_mem(buf, (size_t)n);
    free(buf); fclose(f);
    return fx;
}

void tc_fx_free(tc_fx *fx) {
    if (!fx) return;
    free(fx->meta); free(fx->body); free(fx->field_first); free(fx->lines); free(fx);
}

tc_generation tc_fx_generation(const tc_fx *fx) { return fx->gen; }
int tc_fx_fields(const tc_fx *fx) { return fx->nfields; }
int tc_fx_select_fields(const tc_fx *fx) { return fx->select_fields; }
int tc_fx_recorded_main(const tc_fx *fx) { return fx->rec_main; }
int tc_fx_recorded_preview(const tc_fx *fx) { return fx->rec_prev; }
const char *tc_fx_meta(const tc_fx *fx) { return fx->meta; }
int tc_fx_default_speed(const tc_fx *fx) { return strstr(fx->meta, "\"default_speed\"") ? meta_int(fx->meta, "default_speed") : 99; }

/* Rewrite a video-source mux field (bits 10-8, values 0..3 = the inputs) through the recorded -> current
   map. Bit 11 beside it is a flag of its own (the bus WIPE bits in EH2, USERON in EH1) and is kept. */
static uint16_t remap(uint16_t word, const int8_t *map) {
    int v = (word >> 8) & 0x7;
    if (v <= 3 && map[v] >= 0) word = (uint16_t)((word & 0xF8FF) | (map[v] << 8));
    return word;
}

int tc_fx_play_field(const tc_fx *fx, int k, tc_card *card, int main_now, int preview_now) {
    if (!fx || k < 0 || k >= fx->nfields) return -1;
    int8_t map[4] = { -1, -1, -1, -1 };
    int do_map = 0;
    if (main_now >= 1 && main_now <= 7 && preview_now >= 1 && preview_now <= 7 && fx->rec_main && fx->rec_prev) {
        map[fx->rec_main - 1] = (int8_t)(main_now - 1);
        map[fx->rec_prev - 1] = (int8_t)(preview_now - 1);
        do_map = 1;
    }
    tc_rgba line[TC_LINE_PIXELS];
    for (uint32_t n = fx->field_first[k]; n < fx->field_first[k + 1]; n++) {
        const fx_line *ln = &fx->lines[n];
        int vpos = rd16(ln->hdr);
        tc_header h = { rd16(ln->hdr + 2), rd16(ln->hdr + 4), rd16(ln->hdr + 6), rd16(ln->hdr + 8) };
        const uint8_t *p = ln->runs;
        int x = 0;
        /* Latch mode (a fader bus on position 7 with its WIPE bit): a latching pixel names a source, so the
           video inputs named there follow the buses too. Original card: R line set, source in the G/B/I
           lines. 4000 card: a pixel with the genlock bit (alpha 0), source in colour bits b2, r2, r1. */
        int latch = 0;
        if (do_map) {
            const tc_regs *rg = tc_card_regs(card);
            latch = (tc_bm(rg) == TC_MUX_SEVEN && tc_bmwipe(rg)) || (tc_am(rg) == TC_MUX_SEVEN && tc_amwipe(rg));
        }
        if (fx->runfmt == 0) {
            if (fx->gen != TC_ORIGINAL) latch = 0;
            for (uint32_t r = 0; r < ln->nruns; r++, p += 3) {
                int cnt = rd16(p); int code = p[2] & 0xF;
                if (latch && (code & 1) && (code >> 1) <= 3 && map[code >> 1] >= 0) code = 1 | (map[code >> 1] << 1);
                tc_rgba col = fx->palette[code];
                for (int c = 0; c < cnt && x < TC_LINE_PIXELS; c++) line[x++] = col;
            }
            while (x < TC_LINE_PIXELS) line[x++] = fx->palette[0];
        } else {
            tc_rgba col = 0;
            for (uint32_t r = 0; r < ln->nruns; r++, p += 6) {
                int cnt = rd16(p); col = rd32(p + 2);
                if (latch) {
                    if (fx->gen == TC_ORIGINAL) {
                        int code = tc_lines_of(TC_ORIGINAL, col);
                        if ((code & 1) && (code >> 1) <= 3 && map[code >> 1] >= 0) col = fx->palette[1 | (map[code >> 1] << 1)];
                    } else if ((col >> 24) == 0) {
                        uint32_t cr = col & 0xFF, cb = (col >> 16) & 0xFF;
                        int code = (int)(((cb >> 2) & 1) | (((cr >> 2) & 1) << 1) | (((cr >> 1) & 1) << 2));
                        if (code <= 3 && map[code] >= 0) {
                            int m = map[code];
                            cb = (cb & ~4u) | ((uint32_t)(m & 1) << 2);
                            cr = (cr & ~6u) | ((uint32_t)((m >> 1) & 1) << 2) | ((uint32_t)((m >> 2) & 1) << 1);
                            col = (col & 0xFF00FF00u) | cr | (cb << 16);
                        }
                    }
                }
                for (int c = 0; c < cnt && x < TC_LINE_PIXELS; c++) line[x++] = col;
            }
            while (x < TC_LINE_PIXELS) line[x++] = col;
        }
        if (do_map) {
            switch (h.r >> 12) {
                case 0xA: h.r = remap(h.r, map); h.g = remap(h.g, map); h.b = remap(h.b, map); break;   /* EH2: AM, IS, BM */
                case 0x4: h.g = remap(h.g, map); break;                                                /* EH1: PV */
                default: break;
            }
        }
        tc_card_line(card, vpos, h, line);
    }
    return tc_card_end_field(card);
}
