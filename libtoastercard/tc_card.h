/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — the card: registers, banks, and per-field composition of the outputs.
 *
 * Port of Copperline's Card (src/toaster/mod.rs take_field/take_line/record_input/
 * produce_outputs, video.rs bus_picture/fader_key, GPL-3.0-or-later).
 *
 * Feeding model: the host hands the card the Amiga's rendered field one line at a time — the
 * line's sprite header (four 16-bit words) and the line's hi-res pixels (TC_LINE_PIXELS RGBA8
 * values from the card's pixel 0, alpha 0 = genlock-transparent) — then calls tc_card_end_field.
 * Every second field (a frame) the card composes Program and Preview from the four inputs,
 * the two banks and the matte generator. Inputs are RGBA pictures TC_PICTURE_W x TC_PICTURE_H
 * supplied by the host before the frame.
 */
#ifndef TC_CARD_H
#define TC_CARD_H

#include <stddef.h>
#include <stdint.h>
#include "tc_composite.h"
#include "tc_regs.h"
#include "tc_framestore.h"
#include "tc_lines.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TC_AMIGA_LINE0 21          /* Amiga line (vpos) carrying framestore line 0/1 */
#define TC_INPUTS 4
#define TC_PICTURE_PIXELS (TC_PICTURE_W * TC_PICTURE_H)

typedef struct tc_card tc_card;

TC_API tc_card *tc_card_create(tc_generation gen);
TC_API void tc_card_destroy(tc_card *c);

/* Inputs 1-4 (n = 0..3): an RGBA picture TC_PICTURE_W x TC_PICTURE_H, or NULL for black.
 * The pointer must stay valid until the next tc_card_end_field. */
TC_API void tc_card_set_input(tc_card *c, int n, const tc_rgba *picture);
/* Key the switcher's interface (USERON) over Preview, as the "preview overlay" option of a real
   installation does; off by default, like the fork's `preview_overlay`. */
TC_API void tc_card_set_preview_overlay(tc_card *c, int on);

/* One line of the field: its header and TC_LINE_PIXELS pixels from the card's pixel 0. */
TC_API void tc_card_line(tc_card *c, int vpos, tc_header h, const tc_rgba *pixels);

/* End of a field. Returns 1 when a frame was composed (every second field); then
 * tc_card_program / tc_card_preview hold the new pictures. */
TC_API int tc_card_end_field(tc_card *c);

TC_API const tc_rgba *tc_card_program(const tc_card *c);
TC_API const tc_rgba *tc_card_preview(const tc_card *c);
/* Audio follows video: how much of the last composed Program came from each video input, 0..1 each (a wipe,
 * DVE or key by picture area, a dissolve by mix level; an input digitised live through the framestore counts
 * as that input). The rest of the picture is framestore stills, matte or black. */
TC_API void tc_card_program_shares(const tc_card *c, float shares[TC_INPUTS]);
TC_API const tc_regs *tc_card_regs(const tc_card *c);
/* Live digitising: record lines with ABSE set (the Switcher's live state, a bank refreshed from the input every
 * field). On by default, as the card does it. Off, those fields are not recorded and the banks keep what they hold;
 * grabs (ABSE clear) still land. For a host whose banks are stills, loaded or frozen, that the effects must not
 * overwrite (the recordings were made from a Switcher in live mode). */
TC_API void tc_card_set_live_record(tc_card *c, int on);
TC_API tc_framestore *tc_card_banks(tc_card *c);   /* pending grabs are encoded first */
TC_API void tc_card_settle(tc_card *c);            /* encode pending grabs into the banks now */
TC_API const tc_framestore *tc_card_banks_raw(const tc_card *c);   /* banks as stored, pending grabs not encoded */

/* Statistics (tests) */
typedef struct tc_stats { uint64_t fields, elh_lines, write_lines, read_requests, record_fields, frames, port_bytes; } tc_stats;
TC_API tc_stats tc_card_stats(const tc_card *c);
/* Diagnostics: whether the card is in live mode this frame (recording with ABSE), the input it digitises
   (-1 none), the bank digitised in the previous field (-1 none). */
TC_API void tc_card_debug_state(const tc_card *c, int *live, int *live_input, int *rec_bank_prev);

/* The card's answer on the parallel port while the beam is on a read-request line: `h` is that line's
 * header, `lines` the line's card-line values (tc_lines_of of each hi-res pixel from the card's pixel 0,
 * TC_LINE_PIXELS of them), `card_pixel` the hi-res pixel the beam is at, counted from the card's pixel 0
 * and already less the read pipeline (TC_READ_PIPELINE_PIXELS). Returns the byte, or -1 when the line is
 * not a read request or the beam is before the data (port of Copperline's port_byte). */
#define TC_READ_PIPELINE_PIXELS 40
TC_API int tc_card_port_byte(tc_card *c, tc_header h, const uint8_t *lines, int card_pixel);

#ifdef __cplusplus
}
#endif
#endif
