/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — card input lines from a pixel colour (see tc_lines.h). */
#include "tc_lines.h"

uint8_t tc_lines_of(tc_generation gen, tc_rgba pixel) {
    uint8_t r = tc_rgba_r(pixel), g = tc_rgba_g(pixel), b = tc_rgba_b(pixel);
    if (gen == TC_ORIGINAL) {
        uint8_t lr = (r & 0x08) != 0, lg = (g & 0x08) != 0, lb = (b & 0x08) != 0, li = (b & 0x01) != 0;
        return (uint8_t)(lr | (lg << 1) | (lb << 2) | (li << 3));
    }
    uint8_t lr = (r & 0x06) != 0;
    uint8_t lg = ((b & 0x04) != 0) || ((g & 0x02) != 0);
    uint8_t lb = ((r & 0x01) != 0) || ((b & 0x01) != 0);
    uint8_t li = ((g & 0x01) != 0) || ((b & 0x02) != 0);
    return (uint8_t)(lr | (lg << 1) | (lb << 2) | (li << 3));
}

uint8_t tc_lines_dve_of(tc_generation gen, tc_rgba pixel) {
    if (gen == TC_ORIGINAL) return tc_lines_of(gen, pixel);
    uint8_t r = tc_rgba_r(pixel), g = tc_rgba_g(pixel);
    uint8_t lr = (r & 0x02) != 0, lg = (g & 0x02) != 0, lb = (r & 0x01) != 0, li = (g & 0x01) != 0;
    return (uint8_t)(lr | (lg << 1) | (lb << 2) | (li << 3));
}

uint8_t tc_lines_key_of(tc_generation gen, tc_rgba pixel) {
    if (gen == TC_ORIGINAL) return tc_lines_of(gen, pixel);
    uint8_t r = tc_rgba_r(pixel), g = tc_rgba_g(pixel), b = tc_rgba_b(pixel);
    uint8_t lr = (r & 0x02) != 0, lg = (g & 0x02) != 0, lb = (b & 0x01) != 0, li = (b & 0x02) != 0;
    return (uint8_t)(lr | (lg << 1) | (lb << 2) | (li << 3));
}
