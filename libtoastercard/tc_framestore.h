/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — the two framestore banks and how the Amiga writes into them.
 *
 * Port of Copperline's FrameStore / store_write_line / Video::grab / framestore_picture
 * (src/toaster/mod.rs, video.rs; GPL-3.0-or-later). Each bank holds 512 lines of 768 samples
 * in a normal and a subcarrier-complemented copy. The picture is lines PICTURE_LINE0..+480,
 * samples PICTURE_X0..+752.
 */
#ifndef TC_FRAMESTORE_H
#define TC_FRAMESTORE_H

#include <stddef.h>
#include <stdint.h>
#include "tc_composite.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TC_LINE_PIXELS 768
#define TC_LINES 512
#define TC_BANKS 2
#define TC_PICTURE_W 752
#define TC_PICTURE_H 480
#define TC_PICTURE_X0 12
#define TC_PICTURE_LINE0 1
#define TC_ZIPPER_SHIFT 16

typedef struct tc_framestore {
    uint8_t data[TC_BANKS][2][TC_LINES][TC_LINE_PIXELS];   /* [bank][complemented][line][sample] */
} tc_framestore;

TC_API void tc_fs_init(tc_framestore *fs);                 /* all zero */
TC_API uint8_t *tc_fs_line(tc_framestore *fs, int bank, int complemented, int line);

/* Store one write line. `nibbles` are the line's 4-bit card-line values, one per Amiga hi-res
 * pixel from the card's pixel 0 (TC_LINE_PIXELS of them). `lust` is EH0 LUST: when clear
 * (the zipper's second pass) the data lands TC_ZIPPER_SHIFT samples to the right and the
 * header pixels left of the bitmap are skipped. */
TC_API void tc_fs_write_line(tc_framestore *fs, int bank, int complemented, int line,
                             int high_nibble, int lust, const uint8_t *nibbles, size_t n);

/* Digitise an RGBA picture (TC_PICTURE_W x TC_PICTURE_H) into a bank (a grab). */
TC_API void tc_fs_grab(tc_framestore *fs, int bank, const tc_rgba *picture);

/* Decode `rows` picture rows of a bank to RGBA (TC_PICTURE_W per row). */
TC_API void tc_fs_picture(const tc_framestore *fs, int bank, int rows, tc_rgba *out);

#ifdef __cplusplus
}
#endif
#endif
