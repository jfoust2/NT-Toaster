/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — digital video effects: the per-line / per-quad address map.
 *
 * Port of Copperline's src/toaster/dve.rs (GPL-3.0-or-later). With EH0 LINP (and LUT) clear the
 * framestore playback follows addresses the Amiga sends with every line: the header's L picks
 * the framestore line (output line shows line 2L + field), and across the line every quad of
 * four card pixels carries an 8-bit source-quad number on the B and I lines (I = high nibble,
 * B = low nibble, first pixel most significant). Codes 0-191 address the line, $E8-$EF are the
 * card's colour quads, $FF is "transparent" (background shows under QUAF), $F8-$FE drop-shadow
 * quads under TRANSQUAD, the rest black.
 */
#ifndef TC_DVE_H
#define TC_DVE_H

#include <stdint.h>
#include "tc_composite.h"
#include "tc_regs.h"
#include "tc_framestore.h"
#include "tc_lines.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TC_QUADS 192
#define TC_QUAF_BYTE 0xFF
#define TC_DVE_SOURCE_ROWS (TC_LINES - TC_PICTURE_LINE0)
#define TC_FIELD_LINES 320

typedef struct tc_dve {
    int rows[TC_PICTURE_H];                  /* source row per picture row, -1 = off the framestore */
    uint8_t quads[TC_PICTURE_H * TC_QUADS];  /* quad code per picture row and card quad */
} tc_dve;

/* Read the addressing off a field kept as per-vpos headers and pixels (TC_FIELD_LINES lines of
 * TC_LINE_PIXELS pixels from the card's pixel 0; `has[vpos]` nonzero where the line exists). */
TC_API void tc_dve_read_field(tc_dve *d, tc_generation gen, const tc_header *hdr, const uint8_t *has, const tc_rgba *px);

/* Whether any line shows a framestore line below the picture. */
TC_API int tc_dve_reaches_below(const tc_dve *d);

/* The effect's picture from a linear one of `src_rows` rows (TC_PICTURE_W each). */
TC_API void tc_dve_apply(const tc_dve *d, const tc_rgba *src, int src_rows, tc_rgba *out);

/* The fader's B weight per pixel: under QUAF every quad but $FF, under TRANSQUAD only the
 * drop-shadow quads, a pixel at a time. */
TC_API void tc_dve_key(const tc_dve *d, int transquad, uint8_t cd, uint8_t *key);

#ifdef __cplusplus
}
#endif
#endif
