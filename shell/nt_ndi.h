/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster — NDI in and out through the NDI runtime, loaded at run time.
 *
 * Nothing from the NDI SDK is compiled in: the functions are fetched from Processing.NDI.Lib.x64.dll
 * (found through NDI_RUNTIME_DIR_V6 / V5 / V4 or the search path) when first needed. Without the
 * runtime, ndi_available() is 0 and everything else is a no-op.
 */
#ifndef NT_NDI_H
#define NT_NDI_H
#include <stdint.h>

typedef struct ndi_send ndi_send;
typedef struct ndi_recv ndi_recv;

int ndi_available(void);                        /* 1 when the runtime loaded; tries once */
const char *ndi_status(void);                   /* a short note: version, or why it is unavailable */

/* sender: one NDI source on the network */
ndi_send *ndi_send_open(const char *name);
void ndi_send_video_bgra(ndi_send *s, const uint32_t *bgra, int w, int h, int fps_n, int fps_d);
void ndi_send_audio_s16(ndi_send *s, const int16_t *interleaved, int frames, int rate, int channels);
void ndi_send_close(ndi_send *s);

/* finder: names of the sources on the network (blocks up to wait_ms) */
int ndi_find_sources(char names[][128], int max, int wait_ms);

/* receiver */
ndi_recv *ndi_recv_open(const char *source_name);
/* Waits up to timeout_ms for a frame. Returns 1 and fills `rgba` (w x h, scaled to fit, black bars) for
   a video frame; 2 for an audio frame, delivering 16-bit interleaved stereo at 48 kHz into `pcm`
   (at most max_frames frames; *frames set); 0 for nothing; -1 when the source is gone. */
int ndi_recv_frame(ndi_recv *r, uint32_t *rgba, int w, int h, int16_t *pcm, int max_frames, int *frames, int timeout_ms);
void ndi_recv_close(ndi_recv *r);

#endif
