/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — line headers and the card's latched control registers.
 *
 * Port of Copperline's src/toaster/regs.rs and the Header classification in mod.rs
 * (GPL-3.0-or-later). Every line of the Amiga's hidden screen carries a 16-pixel sprite
 * header at a fixed horizontal position; its four 16-bit words (one per card line R, G, B, I,
 * bit 15 = the sprite's first pixel) either select and set an extended header (EH0-EH7,
 * EH60-EH6F: bits 11-8 of each word), request a framestore write of this line's samples,
 * request a read-back, or carry nothing.
 */
#ifndef TC_REGS_H
#define TC_REGS_H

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

#define TC_ELH_COUNT 23       /* EH0-EH5, EH60-EH6F, EH7 */
#define TC_ELH_EH6_BASE 6
#define TC_ELH_EH7 22

typedef struct tc_header { uint16_t r, g, b, i; } tc_header;

typedef enum tc_line_kind {
    TC_LINE_ELH,      /* an extended header: `index` */
    TC_LINE_DUMMY,    /* carries nothing */
    TC_LINE_WRITE,    /* framestore write: `line`, `high_nibble`, `complemented` */
    TC_LINE_READ      /* read request: `line`, `pixel`, `complemented` */
} tc_line_kind;

typedef struct tc_line_info {
    tc_line_kind kind;
    int index;          /* ELH */
    int line;           /* WRITE / READ: framestore line 0..511 */
    int high_nibble;    /* WRITE */
    int pixel;          /* READ: pixel within the quad 0..3 */
    int complemented;   /* WRITE / READ */
} tc_line_info;

/* Classify one line header. */
TC_API void tc_header_kind(tc_header h, tc_line_info *out);

/* Mux positions as the headers and latch codes number them. */
typedef enum tc_mux {
    TC_MUX_VID0 = 0, TC_MUX_VID1, TC_MUX_VID2, TC_MUX_VID3,
    TC_MUX_DAC0 = 4, TC_MUX_DAC1 = 5, TC_MUX_ENCODER = 6, TC_MUX_SEVEN = 7
} tc_mux;

/* Where the fader takes its mix from (CDS, EH4 B bits 10-8). */
typedef enum tc_cds {
    TC_CDS_QUAF = 0, TC_CDS_PIXELSW, TC_CDS_TRANSQUAD, TC_CDS_LUMKEY,
    TC_CDS_DIBGR, TC_CDS_DIB, TC_CDS_RGQUAD, TC_CDS_CD
} tc_cds;

/* The latched headers. Values persist until the next header of the same kind. */
typedef struct tc_regs { tc_header elh[TC_ELH_COUNT]; } tc_regs;

TC_API void tc_regs_init(tc_regs *r);                        /* all zero */
TC_API void tc_regs_latch(tc_regs *r, int index, tc_header h);

/* EH0 framestore modes */
TC_API int tc_obr(const tc_regs *r);
TC_API int tc_linp(const tc_regs *r);
TC_API int tc_abse(const tc_regs *r);
TC_API int tc_werb(const tc_regs *r);
TC_API int tc_lut(const tc_regs *r);
TC_API int tc_lust(const tc_regs *r);
TC_API int tc_write_mode(const tc_regs *r);                  /* WERB && !ABSE */
/* EH1 */
TC_API int tc_matte(const tc_regs *r);
TC_API tc_mux tc_lk(const tc_regs *r);
TC_API int tc_useron(const tc_regs *r);
TC_API tc_mux tc_pv(const tc_regs *r);
/* EH2 */
TC_API tc_mux tc_am(const tc_regs *r);
TC_API tc_mux tc_is(const tc_regs *r);
TC_API tc_mux tc_bm(const tc_regs *r);
TC_API int tc_amwipe(const tc_regs *r);
TC_API int tc_bmwipe(const tc_regs *r);
/* EH3 matte colour: MA, MB, MP (4 bits each) and snow */
TC_API void tc_matte_code(const tc_regs *r, uint8_t *ma, uint8_t *mb, uint8_t *mp);
TC_API int tc_snow(const tc_regs *r);
/* EH4 fader */
TC_API uint8_t tc_cd(const tc_regs *r);
TC_API tc_cds tc_cds_mode(const tc_regs *r);
TC_API int tc_no_key_invert(const tc_regs *r);
/* EH68 luma key clip */
TC_API uint8_t tc_lka(const tc_regs *r);

#ifdef __cplusplus
}
#endif
#endif
