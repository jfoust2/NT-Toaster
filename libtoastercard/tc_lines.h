/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — the four card input lines, from an Amiga pixel's colour.
 *
 * The card latches four digital colour lines of the video slot per hi-res pixel. Which colour
 * bits reach them depends on the card generation (Copperline's lines_of, mod.rs):
 *  - original card (ECS wiring): R = r3, G = g3, B = b3, I = b0 of the 12-bit colour
 *    (each 4-bit gun duplicated into 8 bits: bit 3 of the byte is the nibble's bit 3);
 *  - 4000 card (AGA wiring): the Lisa's low colour bits: R line = r bits 1-2, G line = b2 | g1,
 *    B line = r0 | b0, I line = g0 | b1 (the union of the bits the 4.2 switcher's palettes use).
 * The returned nibble is R | G<<1 | B<<2 | I<<3.
 */
#ifndef TC_LINES_H
#define TC_LINES_H

#include <stdint.h>
#include "tc_composite.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum tc_generation { TC_ORIGINAL = 0, TC_4000 = 1 } tc_generation;

TC_API uint8_t tc_lines_of(tc_generation gen, tc_rgba pixel);
/* The 4000 card's AA palettes set each line through two alternative colour bits, but the
   card's blocks are wired to different ones (cop.a / copchip.a comments):
   - DVE playfield (quad labels, colours 0-3): "I/G0 B/R0"      -> tc_lines_dve_of
   - interface planes (keys, latch wipes, overlay): "I/B1 B/B0 G/G1 R/R1" -> tc_lines_key_of
   - sprite headers and framestore write data set both bits: tc_lines_of (the union).
   On the original card all three are the same four lines. */
TC_API uint8_t tc_lines_dve_of(tc_generation gen, tc_rgba pixel);
TC_API uint8_t tc_lines_key_of(tc_generation gen, tc_rgba pixel);

#ifdef __cplusplus
}
#endif
#endif
