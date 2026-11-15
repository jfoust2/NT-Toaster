/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — composite sample format (see tc_composite.h). */
#include "tc_composite.h"
#include <math.h>

#define SCALE (TC_WHITE - TC_BLACK)

int tc_line_phase_positive(size_t line) {
    return ((line / 2 + line % 2) % 2) == 0;
}

static void yiq_of(tc_rgba px, float *y, float *i, float *q) {
    float r = tc_rgba_r(px) / 255.0f, g = tc_rgba_g(px) / 255.0f, b = tc_rgba_b(px) / 255.0f;
    *y = 0.299f * r + 0.587f * g + 0.114f * b;
    *i = 0.596f * r - 0.274f * g - 0.322f * b;
    *q = 0.211f * r - 0.523f * g + 0.312f * b;
}

static uint8_t clamp8(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return (uint8_t)(v * 255.0f + 0.5f);
}

tc_rgba tc_rgba_of_yiq(float y, float i, float q) {
    float r = y + 0.956f * i + 0.621f * q;
    float g = y - 0.272f * i - 0.647f * q;
    float b = y - 1.106f * i + 1.703f * q;
    return tc_rgba_make(clamp8(r), clamp8(g), clamp8(b));
}

static uint8_t code(float v) {
    /* Rust's f32::round: half away from zero. */
    float r = roundf(v);
    if (r < 0.0f) r = 0.0f;
    if (r > 255.0f) r = 255.0f;
    return (uint8_t)r;
}

void tc_encode_line(const tc_rgba *rgba, size_t n, size_t line, uint8_t *normal, uint8_t *complemented) {
    float s = tc_line_phase_positive(line) ? 1.0f : -1.0f;
    for (size_t p = 0; p < n; p++) {
        float y, i, q;
        yiq_of(rgba[p], &y, &i, &q);
        float luma = TC_BLACK + SCALE * y;
        float axis;
        switch (p % 4) {           /* quad axes on a positive line: -I, -Q, +I, +Q */
            case 0: axis = -i; break;
            case 1: axis = -q; break;
            case 2: axis = i; break;
            default: axis = q; break;
        }
        float c = SCALE * axis * s;
        if (normal) normal[p] = code(luma + c);
        if (complemented) complemented[p] = code(luma - c);
    }
}

void tc_decode_line(const uint8_t *normal, const uint8_t *complemented, size_t n, size_t line, tc_rgba *out) {
    if (n == 0) return;
    float s = tc_line_phase_positive(line) ? 1.0f : -1.0f;
#define CHROMA(p) (((float)normal[(p)] - (float)complemented[(p)]) / 2.0f * s * (((p) % 4 < 2) ? -1.0f : 1.0f))
    for (size_t p = 0; p < n; p++) {
        float y = (((float)normal[p] + (float)complemented[p]) / 2.0f - TC_BLACK) / SCALE;
        size_t i_at = (p % 2 == 0) ? p : p - 1;
        size_t q_at = (p % 2 == 0) ? p + 1 : p;
        if (i_at > n - 1) i_at = n - 1;
        if (q_at > n - 1) q_at = n - 1;
        float i = CHROMA(i_at);
        float q = CHROMA(q_at);
        out[p] = tc_rgba_of_yiq(y, i / SCALE, q / SCALE);
    }
#undef CHROMA
}

void tc_decode_single(const uint8_t *samples, size_t n, int positive, tc_rgba *out) {
    if (n == 0) return;
    float s = positive ? 1.0f : -1.0f;
    /* luma: [1 2 1]/4 over samples two apart (notch at the subcarrier) */
#define AT(p) ((float)samples[(p) < 0 ? 0 : ((size_t)(p) > n - 1 ? n - 1 : (size_t)(p))])
    /* chroma of sample p, signed onto its axis */
#define LUMA(p) ((AT((long)(p) - 2) + 2.0f * AT((long)(p)) + AT((long)(p) + 2)) / 4.0f)
#define CHROMA(p0) chroma_at(samples, n, s, (p0))
    for (size_t p = 0; p < n; p++) {
        float y = (LUMA(p) - TC_BLACK) / SCALE;
        size_t i_at = (p % 2 == 0) ? p : p - 1;
        size_t q_at = (p % 2 == 0) ? p + 1 : p;
        float i, q;
        {
            size_t a = i_at, b = i_at ^ 2;
            float ca, cb;
            a = a > n - 1 ? n - 1 : a; b = b > n - 1 ? n - 1 : b;
            ca = ((float)samples[a] - LUMA(a)) * s * ((a % 4 < 2) ? -1.0f : 1.0f);
            cb = ((float)samples[b] - LUMA(b)) * s * ((b % 4 < 2) ? -1.0f : 1.0f);
            i = (ca + cb) / 2.0f;
        }
        {
            size_t a = q_at, b = q_at ^ 2;
            float ca, cb;
            a = a > n - 1 ? n - 1 : a; b = b > n - 1 ? n - 1 : b;
            ca = ((float)samples[a] - LUMA(a)) * s * ((a % 4 < 2) ? -1.0f : 1.0f);
            cb = ((float)samples[b] - LUMA(b)) * s * ((b % 4 < 2) ? -1.0f : 1.0f);
            q = (ca + cb) / 2.0f;
        }
        out[p] = tc_rgba_of_yiq(y, i / SCALE, q / SCALE);
    }
#undef AT
#undef LUMA
#undef CHROMA
}
