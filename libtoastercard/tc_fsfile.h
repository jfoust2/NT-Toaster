/* SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later */
/* libtoastercard — Toaster framestore files in and out of a bank.
 *
 * A framestore file is the card's own sample stream: two interlaced frames of 8-bit 4 fsc composite
 * samples, which is exactly what a bank holds (the normal copy and the subcarrier-complemented copy
 * are the file's frame 1 and frame 2). Two on-disk forms exist, both written by the original card:
 *
 *   Toaster 1.0 (1990-91):      FORM ACBM, 736 x 241, 32 planes, uncompressed, PLTP groups 2..5, one
 *                               241-line field per group (3 over 2 = frame 1, 5 over 4 = frame 2), ABIT.
 *   Toaster 2.0 and 4000 (1991+): FORM ILBM, 752 x 480, 16 planes, PLTP groups 6 (frame 1) and 7
 *                               (frame 2), BODY uncompressed or ByteRun1, standard interleaved rows.
 *
 * The chunk layout and the field order follow John Foust's IFF reader (ic5 tbitmap/iff: readiff.c,
 * toaster.c) and his notes in framestores/README.md. The 2.0 form reads straight into the bank's
 * 752 x 480 picture; the 1.0 form's 736 samples sit TC_FS10_X samples in from the picture's left edge and its 482
 * lines start one bank line above it (both settled against John's decodes of 26 such files).
 */
#ifndef TC_FSFILE_H
#define TC_FSFILE_H
#include "tc_framestore.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { TC_FSFILE_20 = 0, TC_FSFILE_10 = 1 };     /* the on-disk form: ILBM 752x480 (2.0, 4000) or ACBM 736x241 (1.0) */
#define TC_FS10_W 736
#define TC_FS10_FIELD_H 241
#define TC_FS10_X 8                              /* where the 1.0 form's 736 samples sit in the 752 */
#define TC_FS10_DY (-1)                          /* its 482 lines start one line above the 2.0 picture (bank line 0) */

typedef struct tc_fsfile_info {
    int form;                                    /* TC_FSFILE_20 / TC_FSFILE_10 */
    int w, h, planes, compressed;                /* as the BMHD says (h is the field height for 1.0) */
    char fver[96];                               /* the FVER chunk's text, if any */
    char name[80];                               /* the 1.0 form's TEXT chunk (the framestore's name), if any */
} tc_fsfile_info;

/* Load a framestore file into bank `bank` (both copies, picture area only). Returns 0, or a negative
 * error: -1 cannot read, -2 not an IFF framestore, -3 unsupported geometry, -4 bad data. `info` may be NULL. */
TC_API int tc_fsfile_load(const char *path, tc_framestore *fs, int bank, tc_fsfile_info *info);
/* The same from memory. */
TC_API int tc_fsfile_parse(const uint8_t *data, size_t len, tc_framestore *fs, int bank, tc_fsfile_info *info);

/* Write bank `bank` as a framestore file of the given form (uncompressed); `name` (up to 79 chars, may be NULL) goes
 * into the 1.0 form's TEXT chunk, where the 1.0 Switcher kept the framestore's name. Returns 0 or -1. */
TC_API int tc_fsfile_save(const char *path, const tc_framestore *fs, int bank, int form, const char *name);
/* The same into memory: returns the byte count written, or the count needed when `out` is NULL / too small. */
TC_API size_t tc_fsfile_write(uint8_t *out, size_t cap, const tc_framestore *fs, int bank, int form, const char *name);

/* What the file's name says to the Switcher: "NNN.name" style is the user's; nothing is enforced. */
TC_API const char *tc_fsfile_form_name(int form);
TC_API void tc_fsfile_tune(int x, int swap, int dy);   /* test hook: 1.0 sample offset and frame/copy swap */

#ifdef __cplusplus
}
#endif
#endif
