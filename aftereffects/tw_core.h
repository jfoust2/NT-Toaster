/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster wipes for After Effects: the part with no After Effects in it.
 *
 * The recordings pack (pack_ae.py: 'NTAE', a table of effects and their LZMA-packed FXS2 recordings at S, M, F)
 * is opened once; a recording is unpacked on first use and kept in a cache shared by all render threads.
 *
 * Rendering a frame of a transition is stateless: a fresh original card, the Switcher's idle fields with
 * Program = input 1 (the outgoing picture A) and Preview = input 2 (the incoming picture B), then the effect's
 * fields up to the one asked for. Program after that field is the Authentic picture (752 x 480).
 *
 * Clean mode plays the same fields three times with flat pictures (A and B black; A grey; B grey) and reads,
 * for each pixel, how much of A and of B Program shows and what the Switcher added of its own (matte colours,
 * graphics): Program = alpha * A + beta * B + gamma. The host applies those maps to the full-resolution layers.
 * That holds for wipes, dissolves and overlays; an effect that moves the picture (a DVE) is flagged in the pack
 * (tw_classify, run at build time) and plays Authentic in either mode.
 */
#ifndef TW_CORE_H
#define TW_CORE_H
#include <stddef.h>
#include <stdint.h>
#include "../libtoastercard/tc_fx.h"
#ifdef __cplusplus
extern "C" {
#endif

#define TW_W TC_PICTURE_W
#define TW_H TC_PICTURE_H
#define TW_NPIX ((size_t)TW_W * TW_H)
#define TW_FLAG_MOVES 1

typedef struct tw_info {
    char cell[5], label[25];
    int default_speed;              /* 0 S, 1 M, 2 F (the Switcher's default; M when the recording does not say) */
    int flags;                      /* TW_FLAG_MOVES */
    int fields[3];                  /* recorded fields at S, M, F (0: none) */
} tw_info;

/* The pack in memory (it must stay valid). Returns the number of effects, 0 if it is not a pack. */
int tw_open(const uint8_t *pack, size_t len);
int tw_count(void);
const tw_info *tw_get_info(int i);
/* The speed actually used for a request: 0 S, 1 M, 2 F, or -1 for the effect's default; falls back to the
   nearest recorded speed. Returns 0..2, or -1 if the effect has no recording. */
int tw_speed(int i, int want);

/* A recording, unpacked (cached; at most `TW_CACHE_BYTES` kept). NULL if it cannot be unpacked. Release it after use. */
#define TW_CACHE_BYTES ((size_t)1536 << 20)
tc_fx *tw_acquire(int i, int speed);
void tw_release(tc_fx *fx);

/* The transition's own fields (the recording less its select part). */
int tw_run_fields(const tc_fx *fx);

/* Program after run field k (0 .. tw_run_fields-1) with A on input 1 and B on input 2 (TW_W x TW_H tc_rgba each). */
void tw_authentic(const tc_fx *fx, int k, const tc_rgba *a, const tc_rgba *b, tc_rgba *out);
/* The Clean maps after run field k: alpha and beta 0..1 per pixel, gamma 0..1 per pixel and channel (r, g, b). */
void tw_clean(const tc_fx *fx, int k, float *alpha, float *beta, float *gamma3);
/* Whether the effect moves the picture anywhere in its run (slow: plays it four times). */
int tw_classify(const tc_fx *fx, int *frame_out, double *score_out);
/* Set an effect's flags in the pack in memory (classify --write). */
void tw_set_flags(uint8_t *pack, int i, int flags);

#ifdef __cplusplus
}
#endif
#endif
