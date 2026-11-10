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
TC_API const tc_regs *tc_card_regs(const tc_card *c);
TC_API tc_framestore *tc_card_banks(tc_card *c);   /* pending grabs are encoded first */
TC_API void tc_card_settle(tc_card *c);            /* encode pending grabs into the banks now */
TC_API const tc_framestore *tc_card_banks_raw(const tc_card *c);   /* banks as stored, pending grabs not encoded */

/* Statistics (tests) */
typedef struct tc_stats { uint64_t fields, elh_lines, write_lines, read_requests, record_fields, frames; } tc_stats;
TC_API tc_stats tc_card_stats(const tc_card *c);

#ifdef __cplusplus
}
#endif
#endif
