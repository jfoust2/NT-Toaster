/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Unit test for tc_fx: a four-field script (one select field with a header burst, three run fields). */
#include "../tc_fx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const uint8_t SCRIPT[] = { 0x46, 0x58, 0x53, 0x32, 0x00, 0x04, 0x00, 0x3e, 0x00, 0x7b, 0x22, 0x6e, 0x61, 0x6d, 0x65, 0x22, 0x3a, 0x20, 0x22, 0x75, 0x6e, 0x69, 0x74, 0x22, 0x2c, 0x20, 0x22, 0x6d, 0x61, 0x69, 0x6e, 0x22, 0x3a, 0x20, 0x22, 0x31, 0x22, 0x2c, 0x20, 0x22, 0x70, 0x72, 0x65, 0x76, 0x22, 0x3a, 0x20, 0x22, 0x32, 0x22, 0x2c, 0x20, 0x22, 0x73, 0x65, 0x6c, 0x65, 0x63, 0x74, 0x5f, 0x66, 0x69, 0x65, 0x6c, 0x64, 0x73, 0x22, 0x3a, 0x20, 0x31, 0x7d, 0x78, 0xda, 0x63, 0x65, 0x10, 0x61, 0x80, 0x01, 0x46, 0x06, 0x06, 0x66, 0x06, 0x51, 0x06, 0x86, 0x7e, 0x86, 0x12, 0x20, 0x8f, 0x1f, 0xcc, 0x15, 0x63, 0x60, 0x98, 0xcf, 0xf0, 0x1f, 0xa8, 0x08, 0xc2, 0x15, 0x67, 0x60, 0x58, 0xc0, 0xf0, 0x81, 0x41, 0x11, 0xca, 0x95, 0x60, 0x60, 0xf0, 0x61, 0xf8, 0xc8, 0x60, 0x01, 0xe5, 0x32, 0x63, 0x31, 0xec, 0x03, 0x43, 0x01, 0x88, 0xcb, 0xc2, 0xc0, 0xc3, 0xc0, 0xa0, 0xc3, 0xc8, 0xbf, 0x85, 0x91, 0x15, 0xa8, 0x46, 0x0c, 0x87, 0xf8, 0xc0, 0x1b, 0x00, 0x00, 0x88, 0x0f, 0x16, 0x4d };

int main(int argc, char **argv) {
    tc_fx *fx = tc_fx_load_mem(SCRIPT, sizeof SCRIPT);
    CHECK(fx != NULL, "script loads");
    if (!fx) return 1;
    CHECK(tc_fx_generation(fx) == TC_ORIGINAL, "generation");
    CHECK(tc_fx_fields(fx) == 4, "fields %d", tc_fx_fields(fx));
    CHECK(tc_fx_select_fields(fx) == 1, "select fields %d", tc_fx_select_fields(fx));
    CHECK(tc_fx_recorded_main(fx) == 1 && tc_fx_recorded_preview(fx) == 2, "recorded buses %d %d", tc_fx_recorded_main(fx), tc_fx_recorded_preview(fx));
    CHECK(strstr(tc_fx_meta(fx), "unit") != NULL, "meta text");
    CHECK(tc_fx_play_field(fx, 4, NULL, 0, 0) == -1, "bad index");

    /* as recorded: AM = Vid0, BM = Vid1, PV = Vid1, CDS = Dibgr */
    tc_card *c = tc_card_create(TC_ORIGINAL);
    for (int k = 0; k < 4; k++) CHECK(tc_fx_play_field(fx, k, c, 0, 0) >= 0, "field %d plays", k);
    const tc_regs *r = tc_card_regs(c);
    CHECK(tc_am(r) == TC_MUX_VID0 && tc_bm(r) == TC_MUX_VID1 && tc_pv(r) == TC_MUX_VID1, "muxes as recorded");
    CHECK(tc_cds_mode(r) == TC_CDS_DIBGR, "fader mode");
    tc_card_destroy(c);

    /* remapped: Main = input 3, Preview = input 4 */
    c = tc_card_create(TC_ORIGINAL);
    for (int k = 0; k < 4; k++) tc_fx_play_field(fx, k, c, 3, 4);
    r = tc_card_regs(c);
    CHECK(tc_am(r) == TC_MUX_VID2 && tc_bm(r) == TC_MUX_VID3 && tc_pv(r) == TC_MUX_VID3, "muxes remapped");
    tc_card_destroy(c);

    CHECK(tc_fx_load_mem(SCRIPT, 8) == NULL, "truncated script rejected");
    tc_fx_free(fx);

    if (argc > 1) {            /* optional: load a real script file and play it through */
        tc_fx *big = tc_fx_load_file(argv[1]);
        CHECK(big != NULL, "file %s loads", argv[1]);
        if (big) {
            tc_card *cc = tc_card_create(tc_fx_generation(big));
            int frames = 0;
            for (int k = 0; k < tc_fx_fields(big); k++) frames += tc_fx_play_field(big, k, cc, 0, 0) == 1;
            printf("%s: %d fields (%d select), %d frames composed\n", argv[1], tc_fx_fields(big), tc_fx_select_fields(big), frames);
            tc_card_destroy(cc); tc_fx_free(big);
        }
    }
    if (failures) { printf("tc_fx: %d FAILED\n", failures); return 1; }
    printf("tc_fx: all tests passed\n");
    return 0;
}
