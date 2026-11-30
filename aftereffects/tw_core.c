/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster wipes for After Effects: the pack, the recordings cache and the renders. See tw_core.h. */
#include "tw_core.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../libtoastercard/lzma/LzmaDec.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static SRWLOCK g_lock = SRWLOCK_INIT;
#define LOCK() AcquireSRWLockExclusive(&g_lock)
#define UNLOCK() ReleaseSRWLockExclusive(&g_lock)
#else
#include <pthread.h>
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&g_lock)
#define UNLOCK() pthread_mutex_unlock(&g_lock)
#endif

#define MAXFX 256
#define ENTRY 68
static const uint8_t *g_pack; static size_t g_packlen;
static tw_info g_info[MAXFX]; static int g_n;
static uint32_t g_off[MAXFX][3], g_len[MAXFX][3];

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

int tw_open(const uint8_t *pack, size_t len) {
    g_n = 0;
    if (!pack || len < 12 || memcmp(pack, "NTAE", 4) || rd32(pack + 4) != 1) return 0;
    int n = (int)rd32(pack + 8);
    if (n > MAXFX || 12 + (size_t)n * ENTRY > len) return 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *e = pack + 12 + (size_t)i * ENTRY;
        tw_info *t = &g_info[i];
        memset(t, 0, sizeof *t);
        memcpy(t->cell, e, 4); memcpy(t->label, e + 4, 24);
        int ds = (int8_t)e[28];
        t->default_speed = ds == -1 ? 0 : ds == 1 ? 2 : 1;
        t->flags = e[29];
        for (int s = 0; s < 3; s++) {
            g_off[i][s] = rd32(e + 32 + 12 * s); g_len[i][s] = rd32(e + 36 + 12 * s); t->fields[s] = (int)rd32(e + 40 + 12 * s);
            if ((size_t)g_off[i][s] + g_len[i][s] > len) g_len[i][s] = 0;
            if (!g_len[i][s]) t->fields[s] = 0;
        }
    }
    g_pack = pack; g_packlen = len; g_n = n;
    return n;
}
int tw_count(void) { return g_n; }
const tw_info *tw_get_info(int i) { return i >= 0 && i < g_n ? &g_info[i] : NULL; }
void tw_set_flags(uint8_t *pack, int i, int flags) { pack[12 + (size_t)i * ENTRY + 29] = (uint8_t)flags; if (i >= 0 && i < g_n) g_info[i].flags = flags; }

int tw_speed(int i, int want) {
    if (i < 0 || i >= g_n) return -1;
    if (want < 0 || want > 2) want = g_info[i].default_speed;
    static const int order[3][3] = { { 0, 1, 2 }, { 1, 0, 2 }, { 2, 1, 0 } };
    for (int k = 0; k < 3; k++) if (g_len[i][order[want][k]]) return order[want][k];
    return -1;
}

/* ---------------------------------------------------------------- the recordings cache */
static void *lz_alloc(ISzAllocPtr p, size_t size) { (void)p; return malloc(size); }
static void lz_free(ISzAllocPtr p, void *a) { (void)p; free(a); }
static const ISzAlloc g_lzalloc = { lz_alloc, lz_free };

typedef struct { tc_fx *fx; int i, s, refs; size_t bytes; unsigned long long used; } slot_t;
static slot_t g_cache[64]; static unsigned long long g_tick;

static tc_fx *unpack(int i, int s, size_t *bytes) {
    const uint8_t *d = g_pack + g_off[i][s]; size_t len = g_len[i][s];
    if (len < 4 + LZMA_PROPS_SIZE + 8) return NULL;
    size_t raw = rd32(d);
    uint8_t *out = (uint8_t *)malloc(raw ? raw : 1);
    if (!out) return NULL;
    SizeT dst = raw, src = len - 4 - LZMA_PROPS_SIZE - 8; ELzmaStatus st;
    SRes r = LzmaDecode(out, &dst, d + 4 + LZMA_PROPS_SIZE + 8, &src, d + 4, LZMA_PROPS_SIZE, LZMA_FINISH_ANY, &st, &g_lzalloc);
    tc_fx *fx = (r == SZ_OK && dst == raw) ? tc_fx_load_mem(out, raw) : NULL;
    free(out);
    *bytes = raw;
    return fx;
}

tc_fx *tw_acquire(int i, int s) {
    if (i < 0 || i >= g_n || s < 0 || s > 2 || !g_len[i][s]) return NULL;
    LOCK();
    for (int k = 0; k < 64; k++) if (g_cache[k].fx && g_cache[k].i == i && g_cache[k].s == s) { g_cache[k].refs++; g_cache[k].used = ++g_tick; UNLOCK(); return g_cache[k].fx; }
    UNLOCK();
    size_t bytes = 0;
    tc_fx *fx = unpack(i, s, &bytes);          /* outside the lock: other threads keep rendering */
    if (!fx) return NULL;
    LOCK();
    for (int k = 0; k < 64; k++) if (g_cache[k].fx && g_cache[k].i == i && g_cache[k].s == s) {   /* another thread was quicker */
        g_cache[k].refs++; g_cache[k].used = ++g_tick; UNLOCK(); tc_fx_free(fx); return g_cache[k].fx;
    }
    /* make room: drop the least recently used recordings nobody is playing */
    for (;;) {
        size_t total = bytes; int free_slot = -1, victim = -1;
        for (int k = 0; k < 64; k++) {
            if (!g_cache[k].fx) { if (free_slot < 0) free_slot = k; continue; }
            total += g_cache[k].bytes;
            if (!g_cache[k].refs && (victim < 0 || g_cache[k].used < g_cache[victim].used)) victim = k;
        }
        if ((total <= TW_CACHE_BYTES && free_slot >= 0) || victim < 0) {
            if (free_slot < 0) { UNLOCK(); return fx; }   /* every slot busy: hand it out uncached (tw_release frees it) */
            slot_t *c = &g_cache[free_slot]; c->fx = fx; c->i = i; c->s = s; c->refs = 1; c->bytes = bytes; c->used = ++g_tick;
            UNLOCK(); return fx;
        }
        tc_fx_free(g_cache[victim].fx); memset(&g_cache[victim], 0, sizeof g_cache[victim]);
    }
}
void tw_release(tc_fx *fx) {
    if (!fx) return;
    LOCK();
    for (int k = 0; k < 64; k++) if (g_cache[k].fx == fx) { g_cache[k].refs--; UNLOCK(); return; }
    UNLOCK();
    tc_fx_free(fx);
}

int tw_run_fields(const tc_fx *fx) { return fx ? tc_fx_fields(fx) - tc_fx_select_fields(fx) : 0; }

/* ---------------------------------------------------------------- playing */
/* One idle field as the Switcher 2.0 sends it: the six-line header burst (a plain cut, Program = input 1,
   Preview = input 2) and address headers on the other picture lines (as NT-Toaster's shell and web engine). */
static int idle_field(tc_card *card, int with_burst) {
    tc_rgba line[TC_LINE_PIXELS];
    tc_rgba bg = tc_rgba_make(0x77, 0x77, 0x66);
    for (int p = 0; p < TC_LINE_PIXELS; p++) line[p] = bg;
    const int am = 0, pv = 1, lk = 4, fill = am, lka = 128;
    tc_header burst[6] = {
        { 0x8F00, 0x7400, 0x0000, 0x0F00 }, { 0x9F00, 0xFF00, 0x1700, 0x0F00 },
        { (uint16_t)(0xA000 | (am << 8)), 0xF000, (uint16_t)(0x2000 | (fill << 8)), 0x0F00 },
        { (uint16_t)(0x4800 | (lk << 8)), (uint16_t)(0xF000 | (pv << 8)), 0x3800, 0x0F00 },
        { (uint16_t)(0xB000 | ((lka & 15) << 8)), (uint16_t)(0xF000 | ((lka >> 4) << 8)), 0x4800, 0x0F00 }, { 0x8F00, 0x7500, 0x5100, 0x0F00 } };
    for (int vpos = 20; vpos < 305; vpos++) {
        int row = vpos - 21;
        tc_header h = { 0, 0, 0, 0 };
        if (row >= 0 && row < 241) {
            if (with_burst && row < 6) h = burst[row];
            else { h.r = 0xF000; h.g = 0x7000; h.b = (uint16_t)((row & 15) << 12); h.i = (uint16_t)((row >> 4) << 12); }
        }
        tc_card_line(card, vpos, h, line);
    }
    return tc_card_end_field(card);
}

/* A card in the state the Switcher leaves before AUTO: inputs set, buses told, a frame composed. */
static tc_card *ready_card(const tc_rgba *a, const tc_rgba *b) {
    tc_card *card = tc_card_create(TC_ORIGINAL);
    if (!card) return NULL;
    tc_card_set_input(card, 0, a); tc_card_set_input(card, 1, b);
    for (int k = 0; k < 6; k++) idle_field(card, k < 4);
    return card;
}
static void play_to(const tc_fx *fx, tc_card *card, int k) {
    int a = tc_fx_select_fields(fx), n = tc_fx_fields(fx);
    int last = a + k; if (last > n - 1) last = n - 1;
    for (int f = a; f <= last; f++) tc_fx_play_field(fx, f, card, 1, 2);
}

void tw_authentic(const tc_fx *fx, int k, const tc_rgba *a, const tc_rgba *b, tc_rgba *out) {
    tc_card *card = ready_card(a, b);
    if (!card) { memset(out, 0, TW_NPIX * sizeof *out); return; }
    if (fx) play_to(fx, card, k);
    memcpy(out, tc_card_program(card), TW_NPIX * sizeof *out);
    tc_card_destroy(card);
}

/* ---------------------------------------------------------------- Clean maps */
#define GREY 200
static float luma(tc_rgba p) { return 0.299f * (float)(p & 0xFF) + 0.587f * (float)((p >> 8) & 0xFF) + 0.114f * (float)((p >> 16) & 0xFF); }
static tc_rgba *flat(uint8_t v) { tc_rgba *p = (tc_rgba *)malloc(TW_NPIX * sizeof *p); if (p) for (size_t i = 0; i < TW_NPIX; i++) p[i] = tc_rgba_make(v, v, v); return p; }

/* What the card makes of a black and of a grey picture: Program's mean over the middle of the frame. */
static float g_kb[3], g_yb, g_yg; static int g_calibrated;
static void mean_mid(const tc_rgba *p, float m[3]) {
    double s[3] = { 0, 0, 0 }; long n = 0;
    for (int y = TW_H / 4; y < TW_H * 3 / 4; y++) for (int x = TW_W / 4; x < TW_W * 3 / 4; x++) {
        tc_rgba c = p[(size_t)y * TW_W + x]; s[0] += c & 0xFF; s[1] += (c >> 8) & 0xFF; s[2] += (c >> 16) & 0xFF; n++;
    }
    for (int c = 0; c < 3; c++) m[c] = (float)(s[c] / n);
}
static void calibrate(void) {
    LOCK(); int done = g_calibrated; UNLOCK();
    if (done) return;
    tc_rgba *black = flat(0), *grey = flat(GREY), *out = (tc_rgba *)malloc(TW_NPIX * sizeof *out);
    float kb[3], kg[3];
    tw_authentic(NULL, 0, black, black, out); mean_mid(out, kb);
    tw_authentic(NULL, 0, grey, black, out); mean_mid(out, kg);
    free(black); free(grey); free(out);
    LOCK();
    memcpy(g_kb, kb, sizeof kb);
    g_yb = 0.299f * kb[0] + 0.587f * kb[1] + 0.114f * kb[2];
    g_yg = 0.299f * kg[0] + 0.587f * kg[1] + 0.114f * kg[2];
    g_calibrated = 1;
    UNLOCK();
}
static float snap01(float v) { return v < 0.02f ? 0.0f : v > 0.98f ? 1.0f : v; }

void tw_clean(const tc_fx *fx, int k, float *alpha, float *beta, float *gamma3) {
    calibrate();
    tc_rgba *black = flat(0), *grey = flat(GREY);
    tc_rgba *p00 = (tc_rgba *)malloc(TW_NPIX * sizeof(tc_rgba)), *p10 = (tc_rgba *)malloc(TW_NPIX * sizeof(tc_rgba)), *p01 = (tc_rgba *)malloc(TW_NPIX * sizeof(tc_rgba));
    tw_authentic(fx, k, black, black, p00);
    tw_authentic(fx, k, grey, black, p10);
    tw_authentic(fx, k, black, grey, p01);
    float span = g_yg - g_yb, unit = (GREY / 255.0f) / (span > 1 ? span : 1);
    for (size_t i = 0; i < TW_NPIX; i++) {
        float y00 = luma(p00[i]);
        alpha[i] = snap01((luma(p10[i]) - y00) / span);
        beta[i] = snap01((luma(p01[i]) - y00) / span);
        tc_rgba c = p00[i];
        float r = ((float)(c & 0xFF) - g_kb[0]) * unit, g = ((float)((c >> 8) & 0xFF) - g_kb[1]) * unit, b = ((float)((c >> 16) & 0xFF) - g_kb[2]) * unit;
        gamma3[3 * i] = r < 0.02f ? 0.0f : r > 1 ? 1.0f : r;
        gamma3[3 * i + 1] = g < 0.02f ? 0.0f : g > 1 ? 1.0f : g;
        gamma3[3 * i + 2] = b < 0.02f ? 0.0f : b > 1 ? 1.0f : b;
    }
    free(black); free(grey); free(p00); free(p10); free(p01);
}

/* ---------------------------------------------------------------- does the effect move the picture? */
/* Five cards play the effect side by side: both inputs black; A grey; A a diagonal ramp; B grey; B a ramp.
   Where a source shows fully (its grey card says so), the ramp card must show the ramp at the same place;
   a DVE shows it moved, scaled or turned. */
static float ramp_at(int x, int y) { return 20.0f + 200.0f * (0.5f * x / (TW_W - 1) + 0.5f * y / (TW_H - 1)); }
int tw_classify(const tc_fx *fx, int *frame_out, double *score_out) {
    calibrate();
    tc_rgba *black = flat(0), *grey = flat(GREY), *ramp = (tc_rgba *)malloc(TW_NPIX * sizeof(tc_rgba));
    for (int y = 0; y < TW_H; y++) for (int x = 0; x < TW_W; x++) { uint8_t v = (uint8_t)(ramp_at(x, y) + 0.5f); ramp[(size_t)y * TW_W + x] = tc_rgba_make(v, v, v); }
    tc_card *c00 = ready_card(black, black), *cag = ready_card(grey, black), *car = ready_card(ramp, black), *cbg = ready_card(black, grey), *cbr = ready_card(black, ramp);
    tc_card *cards[5] = { c00, cag, car, cbg, cbr };
    int a = tc_fx_select_fields(fx), n = tc_fx_fields(fx), worst_frame = -1; double worst = 0;
    float span = g_yg - g_yb;
    for (int f = a; f < n; f++) {
        int composed = 0;
        for (int c = 0; c < 5; c++) composed |= tc_fx_play_field(fx, f, cards[c], 1, 2) == 1;
        if (!composed) continue;
        const tc_rgba *p00 = tc_card_program(c00);
        for (int side = 0; side < 2; side++) {
            const tc_rgba *pg = tc_card_program(side ? cbg : cag), *pr = tc_card_program(side ? cbr : car);
            long full = 0, bad = 0;
            for (int y = 8; y < TW_H - 8; y += 2) for (int x = 16; x < TW_W - 16; x += 2) {
                size_t i = (size_t)y * TW_W + x;
                float y00 = luma(p00[i]);
                if ((luma(pg[i]) - y00) / span < 0.97f) continue;
                full++;
                float got = (luma(pr[i]) - y00) / span * GREY;
                if (fabsf(got - ramp_at(x, y)) > 18.0f) bad++;
            }
            double score = full > (long)(TW_NPIX / 4 / 50) ? (double)bad / full : 0;
            if (score > worst) { worst = score; worst_frame = f - a; }
        }
    }
    for (int c = 0; c < 5; c++) tc_card_destroy(cards[c]);
    free(black); free(grey); free(ramp);
    if (frame_out) *frame_out = worst_frame;
    if (score_out) *score_out = worst;
    return worst > 0.05;
}
