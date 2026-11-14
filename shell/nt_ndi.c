/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster — NDI in and out through the NDI runtime (see nt_ndi.h).
 *
 * The structures below follow the NDI SDK's C ABI (Processing.NDI.structs.h, SDK 4 to 6); the function
 * names are the DLL's exports. Written without the runtime at hand: unverified until it is installed.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "nt_ndi.h"

/* ---- the SDK's types */
typedef struct { const char *p_ndi_name; const char *p_url_address; } NDIlib_source_t;
typedef struct {
    int xres, yres; int FourCC; int frame_rate_N, frame_rate_D; float picture_aspect_ratio;
    int frame_format_type; int64_t timecode; uint8_t *p_data; int line_stride_in_bytes;
    const char *p_metadata; int64_t timestamp;
} NDIlib_video_frame_v2_t;
typedef struct {
    int sample_rate, no_channels, no_samples; int64_t timecode; float *p_data; int channel_stride_in_bytes;
    const char *p_metadata; int64_t timestamp;
} NDIlib_audio_frame_v2_t;
typedef struct { int sample_rate, no_channels, no_samples; int64_t timecode; int reference_level; int16_t *p_data; } NDIlib_audio_frame_interleaved_16s_t;
typedef struct { int length; int64_t timecode; char *p_data; } NDIlib_metadata_frame_t;
typedef struct { const char *p_ndi_name; const char *p_groups; bool clock_video, clock_audio; } NDIlib_send_create_t;
typedef struct { bool show_local_sources; const char *p_groups; const char *p_extra_ips; } NDIlib_find_create_t;
typedef struct { NDIlib_source_t source_to_connect_to; int color_format; int bandwidth; bool allow_video_fields; const char *p_ndi_recv_name; } NDIlib_recv_create_v3_t;

#define FOURCC(a, b, c, d) ((int)((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24)))
enum { FOURCC_UYVY = FOURCC('U', 'Y', 'V', 'Y'), FOURCC_BGRA = FOURCC('B', 'G', 'R', 'A'), FOURCC_BGRX = FOURCC('B', 'G', 'R', 'X'),
       FOURCC_RGBA = FOURCC('R', 'G', 'B', 'A'), FOURCC_RGBX = FOURCC('R', 'G', 'B', 'X'), FOURCC_UYVA = FOURCC('U', 'Y', 'V', 'A') };
enum { FRAME_PROGRESSIVE = 1 };
enum { RECV_COLOR_BGRX_BGRA = 0, RECV_BANDWIDTH_HIGHEST = 100 };
enum { FT_NONE = 0, FT_VIDEO = 1, FT_AUDIO = 2, FT_METADATA = 3, FT_ERROR = 4, FT_STATUS_CHANGE = 100 };
#define TIMECODE_SYNTHESIZE INT64_MAX

/* ---- the DLL's functions */
static struct {
    HMODULE dll; int tried, ok; char status[160];
    bool (*initialize)(void);
    void *(*find_create_v2)(const NDIlib_find_create_t *);
    void (*find_destroy)(void *);
    bool (*find_wait_for_sources)(void *, uint32_t);
    const NDIlib_source_t *(*find_get_current_sources)(void *, uint32_t *);
    void *(*send_create)(const NDIlib_send_create_t *);
    void (*send_destroy)(void *);
    void (*send_send_video_v2)(void *, const NDIlib_video_frame_v2_t *);
    void (*util_send_send_audio_interleaved_16s)(void *, const NDIlib_audio_frame_interleaved_16s_t *);
    void *(*recv_create_v3)(const NDIlib_recv_create_v3_t *);
    void (*recv_destroy)(void *);
    int (*recv_capture_v2)(void *, NDIlib_video_frame_v2_t *, NDIlib_audio_frame_v2_t *, NDIlib_metadata_frame_t *, uint32_t);
    void (*recv_free_video_v2)(void *, const NDIlib_video_frame_v2_t *);
    void (*recv_free_audio_v2)(void *, const NDIlib_audio_frame_v2_t *);
    void (*recv_free_metadata)(void *, const NDIlib_metadata_frame_t *);
    void (*util_audio_to_interleaved_16s_v2)(const NDIlib_audio_frame_v2_t *, NDIlib_audio_frame_interleaved_16s_t *);
    const char *(*version)(void);
} N;

#define LOAD(field, name) do { *(FARPROC *)&N.field = GetProcAddress(N.dll, name); if (!N.field) { _snprintf(N.status, sizeof N.status, "NDI runtime lacks %s", name); return 0; } } while (0)

int ndi_available(void) {
    if (N.tried) return N.ok;
    N.tried = 1;
    const char *dirs[] = { getenv("NDI_RUNTIME_DIR_V6"), getenv("NDI_RUNTIME_DIR_V5"), getenv("NDI_RUNTIME_DIR_V4"),
                           "C:/Program Files/NDI/NDI 6 Runtime/v6", "C:/Program Files/NDI/NDI 6 Tools/Runtime",
                           "C:/Program Files/NDI/NDI 5 Runtime/v5", "C:/Program Files/NDI/NDI 5 Tools/Runtime", NULL };
    for (int i = 0; i < 8 && !N.dll; i++) {
        char path[MAX_PATH];
        if (dirs[i]) { _snprintf(path, sizeof path, "%s\\Processing.NDI.Lib.x64.dll", dirs[i]); N.dll = LoadLibraryA(path); }
        else N.dll = LoadLibraryA("Processing.NDI.Lib.x64.dll");
    }
    if (!N.dll) { strcpy(N.status, "NDI runtime not found (install NDI Tools or the NDI runtime from ndi.video)"); return 0; }
    LOAD(initialize, "NDIlib_initialize");
    LOAD(find_create_v2, "NDIlib_find_create_v2"); LOAD(find_destroy, "NDIlib_find_destroy");
    LOAD(find_wait_for_sources, "NDIlib_find_wait_for_sources"); LOAD(find_get_current_sources, "NDIlib_find_get_current_sources");
    LOAD(send_create, "NDIlib_send_create"); LOAD(send_destroy, "NDIlib_send_destroy");
    LOAD(send_send_video_v2, "NDIlib_send_send_video_v2"); LOAD(util_send_send_audio_interleaved_16s, "NDIlib_util_send_send_audio_interleaved_16s");
    LOAD(recv_create_v3, "NDIlib_recv_create_v3"); LOAD(recv_destroy, "NDIlib_recv_destroy"); LOAD(recv_capture_v2, "NDIlib_recv_capture_v2");
    LOAD(recv_free_video_v2, "NDIlib_recv_free_video_v2"); LOAD(recv_free_audio_v2, "NDIlib_recv_free_audio_v2"); LOAD(recv_free_metadata, "NDIlib_recv_free_metadata");
    LOAD(util_audio_to_interleaved_16s_v2, "NDIlib_util_audio_to_interleaved_16s_v2");
    *(FARPROC *)&N.version = GetProcAddress(N.dll, "NDIlib_version");
    if (!N.initialize()) { strcpy(N.status, "NDI runtime refused to initialise (CPU not supported?)"); return 0; }
    _snprintf(N.status, sizeof N.status, "%s", N.version ? N.version() : "NDI runtime loaded");
    N.ok = 1;
    return 1;
}

const char *ndi_status(void) { if (!N.tried) ndi_available(); return N.status; }

/* ---- sender */
struct ndi_send { void *inst; uint32_t *buf[2]; int which; size_t cap; };

ndi_send *ndi_send_open(const char *name) {
    if (!ndi_available()) return NULL;
    NDIlib_send_create_t c = { name, NULL, false, false };
    void *inst = N.send_create(&c);
    if (!inst) return NULL;
    ndi_send *s = (ndi_send *)calloc(1, sizeof *s); s->inst = inst;
    return s;
}

void ndi_send_video_bgra(ndi_send *s, const uint32_t *bgra, int w, int h, int fps_n, int fps_d) {
    if (!s) return;
    NDIlib_video_frame_v2_t f; memset(&f, 0, sizeof f);
    f.xres = w; f.yres = h; f.FourCC = FOURCC_BGRX; f.frame_rate_N = fps_n; f.frame_rate_D = fps_d;
    f.picture_aspect_ratio = 4.0f / 3.0f; f.frame_format_type = FRAME_PROGRESSIVE; f.timecode = TIMECODE_SYNTHESIZE;
    f.p_data = (uint8_t *)bgra; f.line_stride_in_bytes = w * 4;
    N.send_send_video_v2(s->inst, &f);                      /* synchronous: the buffer is ours again on return */
}

void ndi_send_audio_s16(ndi_send *s, const int16_t *pcm, int frames, int rate, int channels) {
    if (!s) return;
    NDIlib_audio_frame_interleaved_16s_t a; memset(&a, 0, sizeof a);
    a.sample_rate = rate; a.no_channels = channels; a.no_samples = frames; a.timecode = TIMECODE_SYNTHESIZE; a.reference_level = 0;
    a.p_data = (int16_t *)pcm;
    N.util_send_send_audio_interleaved_16s(s->inst, &a);
}

void ndi_send_close(ndi_send *s) { if (!s) return; N.send_destroy(s->inst); free(s->buf[0]); free(s->buf[1]); free(s); }

/* ---- finder */
int ndi_find_sources(char names[][128], int max, int wait_ms) {
    if (!ndi_available()) return 0;
    NDIlib_find_create_t c = { true, NULL, NULL };
    void *f = N.find_create_v2(&c);
    if (!f) return 0;
    N.find_wait_for_sources(f, (uint32_t)wait_ms);
    uint32_t n = 0; const NDIlib_source_t *src = N.find_get_current_sources(f, &n);
    int k = 0;
    for (uint32_t i = 0; i < n && k < max; i++) if (src[i].p_ndi_name) { strncpy(names[k], src[i].p_ndi_name, 127); names[k][127] = 0; k++; }
    N.find_destroy(f);
    return k;
}

/* ---- receiver */
struct ndi_recv { void *inst; char name[128]; };

ndi_recv *ndi_recv_open(const char *source_name) {
    if (!ndi_available()) return NULL;
    ndi_recv *r = (ndi_recv *)calloc(1, sizeof *r);
    strncpy(r->name, source_name, 127);
    NDIlib_recv_create_v3_t c; memset(&c, 0, sizeof c);
    c.source_to_connect_to.p_ndi_name = r->name; c.color_format = RECV_COLOR_BGRX_BGRA; c.bandwidth = RECV_BANDWIDTH_HIGHEST;
    c.allow_video_fields = false; c.p_ndi_recv_name = "NT-Toaster";
    r->inst = N.recv_create_v3(&c);
    if (!r->inst) { free(r); return NULL; }
    return r;
}

/* Nearest-neighbour scale of a BGRA/BGRX picture into an RGBA w x h frame, aspect kept, black bars. */
static void fit_picture(const uint8_t *src, int sw, int sh, int stride, uint32_t *dst, int w, int h) {
    int dw = w, dh = w * sh / (sw ? sw : 1);
    if (dh > h) { dh = h; dw = h * sw / (sh ? sh : 1); }
    int x0 = (w - dw) / 2, y0 = (h - dh) / 2;
    for (int y = 0; y < h; y++) {
        uint32_t *row = dst + (size_t)y * w;
        if (y < y0 || y >= y0 + dh) { for (int x = 0; x < w; x++) row[x] = 0xFF000000u; continue; }
        const uint8_t *sr = src + (size_t)((y - y0) * sh / dh) * stride;
        for (int x = 0; x < w; x++) {
            if (x < x0 || x >= x0 + dw) { row[x] = 0xFF000000u; continue; }
            const uint8_t *p = sr + (size_t)((x - x0) * sw / dw) * 4;
            row[x] = 0xFF000000u | ((uint32_t)p[2]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[0] << 16);   /* BGRA -> RGBA */
        }
    }
}

int ndi_recv_frame(ndi_recv *r, uint32_t *rgba, int w, int h, int16_t *pcm, int max_frames, int *frames, int timeout_ms) {
    if (!r) return -1;
    NDIlib_video_frame_v2_t v; NDIlib_audio_frame_v2_t a; NDIlib_metadata_frame_t m;
    memset(&v, 0, sizeof v); memset(&a, 0, sizeof a); memset(&m, 0, sizeof m);
    int t = N.recv_capture_v2(r->inst, &v, &a, &m, (uint32_t)timeout_ms);
    if (t == FT_VIDEO) {
        if (v.p_data && (v.FourCC == FOURCC_BGRA || v.FourCC == FOURCC_BGRX)) fit_picture(v.p_data, v.xres, v.yres, v.line_stride_in_bytes, rgba, w, h);
        N.recv_free_video_v2(r->inst, &v);
        return 1;
    }
    if (t == FT_AUDIO) {
        int n = 0;
        if (a.p_data && a.sample_rate == 48000 && a.no_channels >= 1) {
            /* to interleaved 16-bit, then to stereo */
            int ch = a.no_channels, ns = a.no_samples;
            int16_t *tmp = (int16_t *)malloc((size_t)ch * ns * sizeof(int16_t));
            NDIlib_audio_frame_interleaved_16s_t d; memset(&d, 0, sizeof d); d.reference_level = 0; d.p_data = tmp;
            N.util_audio_to_interleaved_16s_v2(&a, &d);
            n = ns < max_frames ? ns : max_frames;
            for (int i = 0; i < n; i++) {
                pcm[2 * i] = tmp[i * ch];
                pcm[2 * i + 1] = tmp[i * ch + (ch > 1 ? 1 : 0)];
            }
            free(tmp);
        }
        N.recv_free_audio_v2(r->inst, &a);
        if (frames) *frames = n;
        return 2;
    }
    if (t == FT_METADATA) { N.recv_free_metadata(r->inst, &m); return 0; }
    if (t == FT_ERROR) return -1;
    return 0;
}

void ndi_recv_close(ndi_recv *r) { if (!r) return; N.recv_destroy(r->inst); free(r); }
