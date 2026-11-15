/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — NTSC composite sample format of the Video Toaster framestore.
 *
 * Port of Copperline's src/toaster/composite.rs (GPL-3.0-or-later), verified against
 * NewTek framestore files: 4 fsc sampling, blanking 60, black 70, white 200, one byte
 * per sample, with a subcarrier-complemented copy of every line.
 */
#ifndef TC_COMPOSITE_H
#define TC_COMPOSITE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(TC_EXPORTS)
#define TC_API __declspec(dllexport)
#else
#define TC_API
#endif

#define TC_BLANK 60.0f
#define TC_BLACK 70.0f
#define TC_WHITE 200.0f

/* RGBA8 pixel packed little-endian: byte 0 = R, 1 = G, 2 = B, 3 = A (as Copperline's u32). */
typedef uint32_t tc_rgba;

static inline tc_rgba tc_rgba_make(uint8_t r, uint8_t g, uint8_t b) {
    return (tc_rgba)r | ((tc_rgba)g << 8) | ((tc_rgba)b << 16) | 0xFF000000u;
}
static inline uint8_t tc_rgba_r(tc_rgba p) { return (uint8_t)p; }
static inline uint8_t tc_rgba_g(tc_rgba p) { return (uint8_t)(p >> 8); }
static inline uint8_t tc_rgba_b(tc_rgba p) { return (uint8_t)(p >> 16); }

/* RGBA from gamma-corrected Y, I, Q on the 0..1 scale (clamped, rounded). */
TC_API tc_rgba tc_rgba_of_yiq(float y, float i, float q);

/* Subcarrier phase of framestore line `line`: nonzero where a quad's first sample lies on -I
 * in the normal copy. */
TC_API int tc_line_phase_positive(size_t line);

/* Encode `n` RGBA pixels of framestore line `line` into the normal and complemented copies. */
TC_API void tc_encode_line(const tc_rgba *rgba, size_t n, size_t line, uint8_t *normal, uint8_t *complemented);

/* Decode `n` samples of a stored line (both copies) back to RGBA. */
TC_API void tc_decode_line(const uint8_t *normal, const uint8_t *complemented, size_t n, size_t line, tc_rgba *out);

/* Decode one copy alone (a single field of moving video): notch filter at the subcarrier. */
TC_API void tc_decode_single(const uint8_t *samples, size_t n, int positive, tc_rgba *out);

#ifdef __cplusplus
}
#endif
#endif
