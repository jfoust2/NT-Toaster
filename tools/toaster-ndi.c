/* SPDX-License-Identifier: GPL-3.0-or-later */
/* toaster-ndi: the NDI side of WinUAE's Toaster card, as its own program.
 *
 * WinUAE (GPL) knows nothing of NDI: with `toaster_ndi=Name` it starts this helper and writes the card's
 * Program and Preview frames to its stdin as TCF1 records (a 32-byte header, then the BGRA picture), and
 * the sound that follows Program as TCA1 records (a 32-byte header, then 16-bit interleaved samples). The
 * helper puts them on the network as the NDI sources "Name Program" and "Name Preview" through the NDI
 * runtime (NDI Tools from ndi.video), loaded at run time by nt_ndi.c; nothing of the NDI SDK is compiled in.
 * The sound goes with "Name Program".
 *
 *   toaster-ndi.exe [Name]                 frames on stdin -> NDI (Name: "WinUAE Toaster")
 *   toaster-ndi.exe --list                 the NDI sources on the network
 *   toaster-ndi.exe --grab SOURCE OUT.ppm  one frame of an NDI source to a PPM (a loop test)
 *
 * A short log goes to toaster-ndi.log beside the program (WinUAE gives the helper no console).
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include "../shell/nt_ndi.h"

typedef struct { char magic[4]; uint32_t which, w, h, frame, fps_n, fps_d, reserved; } tcf1_hdr;
typedef struct { char magic[4]; uint32_t which, rate, channels, frames, reserved[3]; } tca1_hdr;

static FILE *logfile;
static void logline(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    if (logfile) { vfprintf(logfile, fmt, ap); fputc('\n', logfile); fflush(logfile); }
    else { vfprintf(stderr, fmt, ap); fputc('\n', stderr); }
    va_end(ap);
}

static int read_all(void *p, size_t n)
{
    uint8_t *b = (uint8_t *)p;
    while (n) {
        int k = _read(0, b, n > (1u << 20) ? (1u << 20) : (unsigned)n);
        if (k <= 0) return 0;
        b += k; n -= (size_t)k;
    }
    return 1;
}

static int write_ppm(const char *path, const uint32_t *rgba, int w, int h)
{
    FILE *f = fopen(path, "wb"); if (!f) return 0;
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) { uint32_t p = rgba[i]; fputc(p & 255, f); fputc((p >> 8) & 255, f); fputc((p >> 16) & 255, f); }
    fclose(f); return 1;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--list")) {
        if (!ndi_available()) { fprintf(stderr, "%s\n", ndi_status()); return 2; }
        static char names[64][128]; int n = ndi_find_sources(names, 64, 3000);
        for (int i = 0; i < n; i++) printf("%s\n", names[i]);
        return 0;
    }
    if (argc > 3 && !strcmp(argv[1], "--grab")) {
        if (!ndi_available()) { fprintf(stderr, "%s\n", ndi_status()); return 2; }
        ndi_recv *r = ndi_recv_open(argv[2]);
        if (!r) { fprintf(stderr, "cannot open %s\n", argv[2]); return 1; }
        static uint32_t pic[752 * 480]; static int16_t pcm[48000]; int fr, got_video = 0, audio_frames = 0, peak = 0;
        for (int tries = 0; tries < 40 && !(got_video && (audio_frames || tries >= 20)); tries++) {   /* a picture, and a second of sound if any comes */
            int k = ndi_recv_frame(r, pic, 752, 480, pcm, 24000, &fr, 1000);
            if (k == 1 && !got_video) { got_video = 1; if (!write_ppm(argv[3], pic, 752, 480)) { ndi_recv_close(r); return 1; } }
            if (k == 2) { audio_frames += fr; for (int i = 0; i < fr * 2; i++) { int v = pcm[i] < 0 ? -pcm[i] : pcm[i]; if (v > peak) peak = v; } }
            if (k < 0) break;
        }
        ndi_recv_close(r);
        if (!got_video) { fprintf(stderr, "no video from %s\n", argv[2]); return 1; }
        printf("audio: %d sample frames received, peak %d\n", audio_frames, peak);
        return 0;
    }

    const char *name = argc > 1 ? argv[1] : "WinUAE Toaster";
    { char path[MAX_PATH]; GetModuleFileNameA(NULL, path, MAX_PATH); char *s = strrchr(path, '\\'); if (s) strcpy(s + 1, "toaster-ndi.log"); logfile = fopen(path, "w"); }
    logline("toaster-ndi: \"%s\"", name);
    if (!ndi_available()) { logline("%s", ndi_status()); return 2; }
    logline("%s", ndi_status());
    _setmode(0, _O_BINARY);

    ndi_send *send[2] = { NULL, NULL }; const char *jack[2] = { "Program", "Preview" };
    uint8_t *buf = NULL; size_t cap = 0; unsigned frames[2] = { 0, 0 }; unsigned long long audio_frames = 0;
    tcf1_hdr h;
    while (read_all(&h, sizeof h)) {
        int k; size_t need;
        if (!memcmp(h.magic, "TCF1", 4)) {
            if (h.which > 1 || h.w == 0 || h.h == 0 || h.w > 4096 || h.h > 4096) { logline("bad picture record"); return 1; }
            k = (int)h.which; need = (size_t)h.w * h.h * 4;
        } else if (!memcmp(h.magic, "TCA1", 4)) {
            const tca1_hdr *a = (const tca1_hdr *)&h;
            if (a->channels == 0 || a->channels > 8 || a->frames == 0 || a->frames > 480000 || a->rate < 8000 || a->rate > 192000) { logline("bad sound record"); return 1; }
            k = 0; need = (size_t)a->frames * a->channels * 2;                          /* the sound goes with Program */
        } else { logline("bad record"); return 1; }
        if (need > cap) { free(buf); buf = (uint8_t *)malloc(need); cap = need; }
        if (!read_all(buf, need)) break;
        if (!send[k]) {
            char full[256]; _snprintf(full, sizeof full, "%s %s", name, jack[k]);
            send[k] = ndi_send_open(full);
            logline("%s: %s", full, send[k] ? "sending" : "cannot create the NDI sender");
            if (!send[k]) return 1;
        }
        if (h.magic[2] == 'A') { const tca1_hdr *a = (const tca1_hdr *)&h; ndi_send_audio_s16(send[0], (const int16_t *)buf, (int)a->frames, (int)a->rate, (int)a->channels); audio_frames += a->frames; }
        else { ndi_send_video_bgra(send[k], (const uint32_t *)buf, (int)h.w, (int)h.h, (int)h.fps_n, (int)h.fps_d); frames[k]++; }
    }
    logline("end: %u Program, %u Preview frames, %llu sample frames of sound", frames[0], frames[1], audio_frames);
    for (int k = 0; k < 2; k++) ndi_send_close(send[k]);
    return 0;
}
