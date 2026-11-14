/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Unit tests for tc_regs: transcribed from Copperline's regs.rs tests plus header kinds
 * observed in emulator logs (2.0/3.0/3.90 share EH0 R=8E00 G=7400 B=0000 I=0F00). */
#include "../tc_regs.h"
#include <stdio.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static tc_header H(uint16_t r, uint16_t g, uint16_t b, uint16_t i) { tc_header h = { r, g, b, i }; return h; }

static void mux_positions(void) {
    tc_regs r; tc_regs_init(&r);
    tc_regs_latch(&r, 1, H(0x4E00, 0x0D00, 0, 0));
    tc_regs_latch(&r, 2, H(0xA400, 0x0700, 0x0500, 0));
    tc_regs_latch(&r, 4, H(0x9300, 0x0A00, 0x0500, 0));
    CHECK(tc_lk(&r) == TC_MUX_ENCODER, "lk");
    CHECK(tc_useron(&r), "useron");
    CHECK(tc_pv(&r) == TC_MUX_DAC1, "pv");
    CHECK(tc_am(&r) == TC_MUX_DAC0, "am");
    CHECK(tc_is(&r) == TC_MUX_SEVEN, "is");
    CHECK(tc_bm(&r) == TC_MUX_DAC1, "bm");
    CHECK(tc_cd(&r) == 0xA3, "cd %02X", tc_cd(&r));
    CHECK(tc_cds_mode(&r) == TC_CDS_DIB, "cds");
}

static void header_kinds(void) {
    tc_line_info k;
    /* EH0 as every switcher version sends it at idle */
    tc_header eh0 = H(0x8E00, 0x7400, 0x0000, 0x0F00);
    tc_header_kind(eh0, &k);
    CHECK(k.kind == TC_LINE_ELH && k.index == 0, "EH0 header -> ELH 0 (got kind %d index %d)", k.kind, k.index);
    tc_regs r; tc_regs_init(&r); tc_regs_latch(&r, 0, eh0);
    CHECK(!tc_obr(&r) && tc_linp(&r) && !tc_abse(&r) && !tc_werb(&r), "EH0 idle flags: LINP set; OBR, ABSE, WERB clear");
    CHECK(!tc_write_mode(&r), "idle EH0 is not write mode");
    tc_regs_latch(&r, 0, H(0x8E00, 0x7500, 0x0000, 0x0F00));   /* WERB set, as during a framestore write */
    CHECK(tc_write_mode(&r) && tc_werb(&r), "EH0 with WERB is write mode");
    /* EH1 / EH2 / EH3 / EH4 / EH5 select codes */
    tc_header_kind(H(0x4000, 0, 0, 0), &k); CHECK(k.kind == TC_LINE_ELH && k.index == 1, "EH1");
    tc_header_kind(H(0xA000, 0, 0, 0), &k); CHECK(k.kind == TC_LINE_ELH && k.index == 2, "EH2");
    tc_header_kind(H(0x6000, 0, 0, 0), &k); CHECK(k.kind == TC_LINE_ELH && k.index == 3, "EH3");
    tc_header_kind(H(0x9000, 0, 0, 0), &k); CHECK(k.kind == TC_LINE_ELH && k.index == 4, "EH4");
    tc_header_kind(H(0x5000, 0, 0, 0), &k); CHECK(k.kind == TC_LINE_ELH && k.index == 5, "EH5");
    tc_header_kind(H(0xB000, 0, 0x0800, 0), &k); CHECK(k.kind == TC_LINE_ELH && k.index == TC_ELH_EH6_BASE + 8, "EH68 (got %d)", k.index);
    tc_header_kind(H(0x7000, 0, 0, 0), &k); CHECK(k.kind == TC_LINE_ELH && k.index == TC_ELH_EH7, "EH7");
    /* write lines: R=$F000, G = 1 h F1 F0 (bit 15 write, 14 high nibble, 13 complemented, 12 field II) */
    tc_header_kind(H(0xF000, 0xC000, 0x7000, 0x1000), &k);   /* L = 0x17 = 23, field I */
    CHECK(k.kind == TC_LINE_WRITE && k.high_nibble && !k.complemented && k.line == 2 * 23 + 1, "write NH field I line %d", k.line);
    tc_header_kind(H(0xF000, 0x9000, 0x7000, 0x1000), &k);   /* low nibble, field II */
    CHECK(k.kind == TC_LINE_WRITE && !k.high_nibble && !k.complemented && k.line == 2 * 23, "write NL field II line %d", k.line);
    tc_header_kind(H(0xF000, 0xE000, 0xF000, 0xF000), &k);   /* complemented high, L=255 */
    CHECK(k.kind == TC_LINE_WRITE && k.high_nibble && k.complemented && k.line == 511, "write CH L=255 -> line %d", k.line);
    /* read requests: R top nibble = pixel code, G bit13 complemented, bit12 field II */
    tc_header_kind(H(0x0000, 0x0000, 0x4000, 0x0000), &k);
    CHECK(k.kind == TC_LINE_READ && k.pixel == 0 && k.line == 2 * 4 + 1, "read px0 line %d", k.line);
    tc_header_kind(H(0xC000, 0x3000, 0x4000, 0x0000), &k);
    CHECK(k.kind == TC_LINE_READ && k.pixel == 2 && k.complemented && k.line == 8, "read px2 comp field II line %d", k.line);
    /* the 3.0 dummy line R=$F000 G=$7000 L=0, and the 4.2 one with L=255 */
    tc_header_kind(H(0xF000, 0x7000, 0, 0), &k); CHECK(k.kind == TC_LINE_DUMMY, "3.0 dummy");
    tc_header_kind(H(0xF000, 0x7000, 0xF000, 0xF000), &k); CHECK(k.kind == TC_LINE_DUMMY, "4.2 dummy");
}

int main(void) {
    mux_positions();
    header_kinds();
    if (failures) { printf("%d failures\n", failures); return 1; }
    printf("tc_regs: all tests passed\n");
    return 0;
}
