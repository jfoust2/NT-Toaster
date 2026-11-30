/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — effect field scripts (FXS2): the control fields a Toaster effect sends to the
 * card, recorded from the real Switcher (see NT-Toaster/player/fxs.py for the recorder).
 *
 * A script holds, for every field, each line's four header words and its 768 four-bit card codes
 * (run-length coded). Playing a field regenerates the pixels with canonical colours for the card
 * generation and feeds the lines to a tc_card, rewriting the video-input mux nibbles of the
 * extended headers for the buses in use.
 *
 * A script has a select part (fields 0 .. select_fields-1: what the Switcher sends when the effect
 * is chosen; may be empty) and a run part (the transition itself, AUTO).
 *
 * File: "FXS2" | u8 generation | u16 nfields | u16 metalen | meta JSON | zlib stream of
 *       per field: u16 nlines, per line: u16 vpos, 4 x u16 header, u16 nruns, nruns x (u16 count, u8 code).
 *
 * "FXS3" | u8 generation | u8 run format | u16 nfields | u16 metalen | meta JSON | zlib stream: the same
 * layout with two additions, made for the 4000 card, whose effects put full-colour Amiga graphics on
 * the video and whose blocks read different colour bits:
 *   - run format 1: a run is (u16 count, u32 RGBA pixel), the slot pixel itself, nothing regenerated;
 *   - nruns = 0xFFFF: this line's pixels are those of the same line (by position) of the previous field;
 *     nruns = 0xFFFE: of the field before that. The header words are always stored.
 *
 * Bit 7 of the generation byte set: the body follows as it is, not as a zlib stream (a container that compresses
 * the whole file better, as the web version's LZMA-packed scripts do, keeps the body raw inside).
 *
 * Packed (.fxz on Windows, .lzma on the web): u32 LE raw length | an .lzma stream (LZMA-alone: 5 property bytes, 8 size
 * bytes, the data) of a whole FXS2/FXS3 file with its body raw, about five times smaller than the zlib bodies.
 * tc_fx_load_mem/_file read it when libtoastercard is built with TC_LZMA (and lzma/LzmaDec.c compiled in).
 */
#ifndef TC_FX_H
#define TC_FX_H

#include "tc_card.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tc_fx tc_fx;

/* Load a script from memory or from a file. Returns NULL if it is not a valid FXS2 script. */
TC_API tc_fx *tc_fx_load_mem(const uint8_t *data, size_t len);
TC_API tc_fx *tc_fx_load_file(const char *path);
TC_API void tc_fx_free(tc_fx *fx);

TC_API tc_generation tc_fx_generation(const tc_fx *fx);
TC_API int tc_fx_fields(const tc_fx *fx);            /* select part + run part */
TC_API int tc_fx_select_fields(const tc_fx *fx);     /* length of the select part */
TC_API int tc_fx_recorded_main(const tc_fx *fx);     /* Main input 1..4 when recorded (0 = not a plain input) */
TC_API int tc_fx_recorded_preview(const tc_fx *fx);
TC_API const char *tc_fx_meta(const tc_fx *fx);      /* the metadata JSON text */
/* The effect's own default speed as the Switcher reports it when the effect is selected:
   -1 slow, 0 medium, 1 fast; 99 when the script does not say. */
TC_API int tc_fx_default_speed(const tc_fx *fx);

/* Feed field `k` (0 .. fields-1) to the card and end the field. `main_now` / `preview_now` are the
   sources on the Main and Preview buses now: 1..4 = video inputs, 5/6 = the framestore buses (DV1/DV2),
   7 = the background matte; pass 0 to play the muxes as recorded.
   Returns what tc_card_end_field returns (1 when a frame was composed), or -1 on a bad index. */
TC_API int tc_fx_play_field(const tc_fx *fx, int k, tc_card *card, int main_now, int preview_now);

/* The loader's own inflate (RFC 1950 zlib stream): a malloc'd buffer and its length, or NULL. */
TC_API uint8_t *tc_zlib_inflate(const uint8_t *in, size_t inlen, size_t *outlen);

#ifdef __cplusplus
}
#endif
#endif
