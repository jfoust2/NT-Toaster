/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — line headers and latched registers (see tc_regs.h). */
#include "tc_regs.h"
#include <string.h>

static int elh_index(tc_header h) {
    switch (h.r >> 12) {
        case 0x8: return 0;
        case 0x4: return 1;
        case 0xA: return 2;
        case 0x6: return 3;
        case 0x9: return 4;
        case 0x5: return 5;
        case 0xB: return TC_ELH_EH6_BASE + ((h.b >> 8) & 0xF);   /* EH6's page is in the B word */
        case 0x7: return TC_ELH_EH7;
        default: return -1;
    }
}

void tc_header_kind(tc_header h, tc_line_info *out) {
    memset(out, 0, sizeof *out);
    int idx = elh_index(h);
    if (idx >= 0) {
        out->kind = TC_LINE_ELH; out->index = idx; return;
    }
    int l = ((h.i >> 12) << 4) | (h.b >> 12);
    int field_ii = (h.g & 0x1000) != 0;
    out->complemented = (h.g & 0x2000) != 0;
    out->line = 2 * l + (field_ii ? 0 : 1);
    if (h.g & 0x8000) {
        out->kind = TC_LINE_WRITE; out->high_nibble = (h.g & 0x4000) != 0; return;
    }
    switch (h.r >> 12) {            /* pixel-in-quad codes %0000 %0010 %1100 %1110 */
        case 0x0: out->pixel = 0; break;
        case 0x2: out->pixel = 1; break;
        case 0xC: out->pixel = 2; break;
        case 0xE: out->pixel = 3; break;
        default: out->kind = TC_LINE_DUMMY; out->line = 0; out->complemented = 0; return;
    }
    out->kind = TC_LINE_READ;
}

static uint16_t bits(uint16_t w) { return (w >> 8) & 0xF; }
static tc_mux mux_of(uint16_t v) { return (tc_mux)(v & 7); }

/* Power-on values: the extended headers as the switcher's VTSetUp leaves them (the fork's
   ELH_DEFAULTS), so the card behaves sensibly before it has been told otherwise: PV/AM/BM =
   Vid0, CDS = Cd, CD = $FF, matte + LINP + WERB set, ABSE/OBR clear, LKA = $80. */
void tc_regs_init(tc_regs *r) {
    static const struct { int index; tc_header h; } defaults[] = {
        { 0, { 0x8E00, 0x0500, 0x0100, 0x0F00 } },
        { 1, { 0x4800, 0x0000, 0x0F00, 0x0F00 } },
        { 2, { 0xA000, 0x0000, 0x0000, 0x0F00 } },
        { 3, { 0x6000, 0x0000, 0x0000, 0x0F00 } },
        { 4, { 0x9F00, 0x0F00, 0x0700, 0x0F00 } },
        { 5, { 0x5800, 0x0800, 0x0000, 0x0F00 } },
        { TC_ELH_EH6_BASE + 0x8, { 0xB000, 0x0800, 0x0800, 0x0F00 } },
        { TC_ELH_EH6_BASE + 0x9, { 0xB000, 0x0800, 0x0900, 0x0F00 } },
        { TC_ELH_EH6_BASE + 0xA, { 0xB000, 0x0800, 0x0A00, 0x0F00 } },
        { TC_ELH_EH6_BASE + 0xB, { 0xB000, 0x0800, 0x0B00, 0x0F00 } },
    };
    memset(r, 0, sizeof *r);
    for (size_t k = 0; k < sizeof defaults / sizeof defaults[0]; k++) r->elh[defaults[k].index] = defaults[k].h;
}
void tc_regs_latch(tc_regs *r, int index, tc_header h) { if (index >= 0 && index < TC_ELH_COUNT) r->elh[index] = h; }

int tc_obr(const tc_regs *r) { return (r->elh[0].r & 0x0100) != 0; }
int tc_linp(const tc_regs *r) { return (r->elh[0].g & 0x0400) != 0; }
int tc_abse(const tc_regs *r) { return (r->elh[0].g & 0x0200) != 0; }
int tc_werb(const tc_regs *r) { return (r->elh[0].g & 0x0100) != 0; }
int tc_lut(const tc_regs *r) { return (r->elh[0].b & 0x0200) != 0; }
int tc_lust(const tc_regs *r) { return (r->elh[0].i & 0x0100) != 0; }
int tc_write_mode(const tc_regs *r) { return tc_werb(r) && !tc_abse(r); }

int tc_matte(const tc_regs *r) { return (r->elh[1].r & 0x0800) != 0; }
tc_mux tc_lk(const tc_regs *r) { return mux_of(bits(r->elh[1].r)); }
int tc_useron(const tc_regs *r) { return (r->elh[1].g & 0x0800) != 0; }
tc_mux tc_pv(const tc_regs *r) { return mux_of(bits(r->elh[1].g)); }

tc_mux tc_am(const tc_regs *r) { return mux_of(bits(r->elh[2].r)); }
tc_mux tc_is(const tc_regs *r) { return mux_of(bits(r->elh[2].g)); }
tc_mux tc_bm(const tc_regs *r) { return mux_of(bits(r->elh[2].b)); }
int tc_amwipe(const tc_regs *r) { return (r->elh[2].r & 0x0800) != 0; }
int tc_bmwipe(const tc_regs *r) { return (r->elh[2].b & 0x0800) != 0; }

void tc_matte_code(const tc_regs *r, uint8_t *ma, uint8_t *mb, uint8_t *mp) {
    tc_header e = r->elh[3];
    *ma = (uint8_t)bits(e.g); *mb = (uint8_t)bits(e.b); *mp = (uint8_t)bits(e.r);
}
int tc_snow(const tc_regs *r) { return (r->elh[3].i & 0x0100) == 0; }

uint8_t tc_cd(const tc_regs *r) { tc_header e = r->elh[4]; return (uint8_t)((bits(e.g) << 4) | bits(e.r)); }
tc_cds tc_cds_mode(const tc_regs *r) { return (tc_cds)(bits(r->elh[4].b) & 7); }
int tc_no_key_invert(const tc_regs *r) { return (r->elh[4].i & 0x0100) != 0; }

uint8_t tc_lka(const tc_regs *r) { tc_header e = r->elh[TC_ELH_EH6_BASE + 8]; return (uint8_t)((bits(e.g) << 4) | bits(e.r)); }
