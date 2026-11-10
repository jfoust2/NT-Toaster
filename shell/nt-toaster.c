/* NT-Toaster — shell alpha 4.
 *
 * A native Windows switcher built on libtoastercard: four inputs on the left, the Toaster effect grid
 * in the middle (labels and icons read from the user's own install via grid20.dat / grid31.dat,
 * effects played from recorded field scripts), Program and Preview on the right. TAKE cuts, AUTO runs
 * the selected effect at the chosen speed, the T-bar scrubs it by hand. The inputs' sound follows
 * Program.
 *
 * Inputs: drop a video file, a picture or a folder on a tile, or right-click it for a camera or
 * capture device (DirectShow), a network stream (SRT, RTMP, RTSP, HTTP...), the desktop, or an NDI
 * source. Files and devices are decoded by ffmpeg, one child per input: raw RGBA 752x480 at 29.97 on
 * its stdout pipe, 48 kHz stereo sound over a local TCP socket. NDI goes through the NDI runtime.
 *
 * Outputs (right-click the Program monitor, or the Output menu): Program in its own window (double-click
 * or F11 there = full screen), RECORD (MP4 with sound), STREAM (RTMP / SRT / UDP / RTSP), NDI (Program as
 * an NDI source named "NT-Toaster Program"), sound on/off and whether it follows a transition or holds.
 * Preview has its own window too (right-click it). The Card menu switches between the original 1990
 * card with the Toaster 2.0 effects and the Toaster 4000 card with the Toaster 3.1 effects.
 *
 * Effects that come on and hold (frames, borders, loops) are played in two halves: AUTO brings them
 * on and holds, AUTO again takes them off.
 *
 * Keys: 1-4 Program bus, Q W E R Preview bus, B / N background on Program / Preview, Enter TAKE,
 *       Space AUTO, S/M/F speed, PgUp/PgDn page, A sound on/off, C card, O Program window,
 *       F9 record, F10 stream, Esc quit.
 * Command line: nt-toaster [--scripts ROOT] [--ffmpeg EXE] [--in1 SOURCE] .. [--in4 SOURCE] [--mute]
 *               [--card 2000|4000] [--recordings DIR] [--main N] [--prev N] [--stream URL]
 *               [--scale 1|2] [--aspect tv|square] [--dv1 FILE] [--dv2 FILE]   (framestore files into the banks)
 *               [--selftest SECONDS [--snapshot PREFIX]]   (runs effects by itself, saves its own
 *               rendering as PREFIX-n-*.bmp and PREFIX-stats.txt, and exits; for unattended checks)
 * Sources are a path, a URL, "dshow:Camera name", "desktop", "window:Title" or "ndi:Source name".
 * Settings (sources, stream URL) persist in nt-toaster.ini beside the program.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../libtoastercard/tc_fx.h"
#include "../libtoastercard/tc_fsfile.h"
#include "nt_ndi.h"
#include <ctype.h>
static void skin_for_card(int gen);

#define PW TC_PICTURE_W
#define PH TC_PICTURE_H
#define NPIX ((size_t)PW * PH)
#define BUS_DV1 5                       /* bus values: 1..4 inputs, 5/6 the framestore banks (DV1/DV2), 7 the background matte */
#define BUS_DV2 6
#define BUS_BKG 7

/* ------------------------------------------------------------------ configuration */
static char g_scripts_root[MAX_PATH] = "C:\\claude\\toaster\\NT-Toaster\\player\\scripts";
static char g_scripts[MAX_PATH] = "";
static char g_ffmpeg[MAX_PATH] = "C:\\claude\\toaster\\Video-toaster-flyer-main\\target\\release\\ffmpeg.exe";
static char g_recdir[MAX_PATH] = "C:\\claude\\toaster\\NT-Toaster\\recordings";
static char g_exedir[MAX_PATH] = "", g_ini[MAX_PATH] = "";
static char g_stream_url[512] = "";
static double g_selftest = 0;
static char g_snap[MAX_PATH] = "";      /* --snapshot PREFIX: self-test saves PREFIX-n-*.bmp of its own window */
static char g_fx1[8] = "";               /* --fx1 CELL: the self-test's first effect */
static int g_sound = 1;
static int g_hold_sound = 0;                  /* 1: sound stays on the old Program source until a transition ends */
static int g_gen = 0;                   /* 0 = original card + Toaster 2.0 effects, 1 = Toaster 4000 card + 3.1 effects */
static CRITICAL_SECTION g_spawn_lock;   /* one child process is created at a time, so none inherits another's pipe */
static HWND g_hwnd, g_outwnd, g_prevwnd;      /* the switcher; Program and Preview alone in their own windows */
static char g_status[320] = "Drop a video, a picture or a folder on an input, or right-click it for a camera, stream or NDI source.  F1: keys and about.";

static void status(const char *fmt, ...) { va_list ap; va_start(ap, fmt); _vsnprintf(g_status, sizeof g_status - 1, fmt, ap); va_end(ap); g_status[sizeof g_status - 1] = 0; }

/* ------------------------------------------------------------------ settings */
static void ini_get(const char *key, char *out, int cap, const char *def) { GetPrivateProfileStringA("nt-toaster", key, def, out, cap, g_ini); }
static void ini_set(const char *key, const char *val) { WritePrivateProfileStringA("nt-toaster", key, val, g_ini); }

/* ------------------------------------------------------------------ child processes and sockets */
/* A listening socket on an ephemeral local port, not inherited by child processes. */
static SOCKET local_listener(int *port) {
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0;
    int alen = sizeof a;
    if (ls == INVALID_SOCKET) return ls;
    SetHandleInformation((HANDLE)ls, HANDLE_FLAG_INHERIT, 0);
    if (bind(ls, (struct sockaddr *)&a, sizeof a) != 0 || listen(ls, 1) != 0 || getsockname(ls, (struct sockaddr *)&a, &alen) != 0) { closesocket(ls); return INVALID_SOCKET; }
    *port = ntohs(a.sin_port);
    return ls;
}

static SOCKET accept_one(SOCKET listener, int seconds) {
    fd_set fds; FD_ZERO(&fds); FD_SET(listener, &fds);
    struct timeval tv = { seconds, 0 };
    SOCKET s = INVALID_SOCKET;
    if (select(0, &fds, NULL, NULL, &tv) > 0) s = accept(listener, NULL, NULL);
    if (s != INVALID_SOCKET) SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
    return s;
}

/* Start a child with one standard handle on a pipe: mode 0 = its stdout to us, 1 = its stdin from us,
   2 = its stderr to us. Returns our end of the pipe. */
static HANDLE spawn_piped(char *cmd, int mode, HANDLE *process) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE rd, wr, ours = NULL;
    EnterCriticalSection(&g_spawn_lock);
    if (CreatePipe(&rd, &wr, &sa, 8 << 20)) {
        int to_child = mode == 1;
        SetHandleInformation(to_child ? wr : rd, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOA si; PROCESS_INFORMATION pi;
        memset(&si, 0, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = mode == 0 ? wr : NULL; si.hStdInput = to_child ? rd : NULL; si.hStdError = mode == 2 ? wr : GetStdHandle(STD_ERROR_HANDLE);
        if (CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            CloseHandle(pi.hThread); *process = pi.hProcess;
            ours = to_child ? wr : rd; CloseHandle(to_child ? rd : wr);
        } else { CloseHandle(rd); CloseHandle(wr); }
    }
    LeaveCriticalSection(&g_spawn_lock);
    return ours;
}

/* Run a command and collect what it prints on stderr (device listings). */
static int run_collect_stderr(char *cmd, char *out, int cap) {
    HANDLE proc = NULL, rd = spawn_piped(cmd, 2, &proc);
    int n = 0; DWORD got;
    if (!rd) return 0;
    while (n < cap - 1 && ReadFile(rd, out + n, (DWORD)(cap - 1 - n), &got, NULL) && got) n += (int)got;
    out[n] = 0;
    WaitForSingleObject(proc, 5000); TerminateProcess(proc, 0); CloseHandle(proc); CloseHandle(rd);
    return n;
}

/* ------------------------------------------------------------------ inputs */
#define RING_BYTES (48000 * 4)          /* one second of 48 kHz stereo s16 */
enum { SRC_NONE, SRC_FILE, SRC_FOLDER, SRC_URL, SRC_DSHOW, SRC_DESKTOP, SRC_NDI };
typedef struct {
    char src[512];                  /* what is plugged in: path, URL, dshow:NAME, desktop, window:TITLE, ndi:NAME */
    char adev[256];                 /* DirectShow audio device to pair with a camera, or empty */
    CRITICAL_SECTION lock;
    tc_rgba *latest;                /* newest decoded frame */
    unsigned serial;                /* bumps with every new frame */
    HANDLE thread, process;
    volatile LONG stop;
    volatile LONG generation;       /* bumps when the source changes */
    char note[80];                  /* what the thread says about the source */
    /* sound */
    CRITICAL_SECTION alock;
    unsigned char *ring; size_t rpos, rfill;
    unsigned long long abytes;      /* total received (statistics) */
} input_t;
static input_t g_in[4];

static int is_image(const char *p) {
    const char *e = strrchr(p, '.');
    if (!e) return 0;
    return !_stricmp(e, ".png") || !_stricmp(e, ".jpg") || !_stricmp(e, ".jpeg") || !_stricmp(e, ".bmp") || !_stricmp(e, ".ppm") || !_stricmp(e, ".tif") || !_stricmp(e, ".gif");
}

static int source_kind(const char *s) {
    if (!s[0]) return SRC_NONE;
    if (!_strnicmp(s, "dshow:", 6)) return SRC_DSHOW;
    if (!_stricmp(s, "desktop") || !_strnicmp(s, "window:", 7)) return SRC_DESKTOP;
    if (!_strnicmp(s, "ndi:", 4)) return SRC_NDI;
    if (strstr(s, "://")) return SRC_URL;
    DWORD attr = GetFileAttributesA(s);
    if (attr == INVALID_FILE_ATTRIBUTES) return SRC_FILE;              /* missing for now: the thread keeps looking */
    return (attr & FILE_ATTRIBUTE_DIRECTORY) ? SRC_FOLDER : SRC_FILE;
}

static void ring_push(input_t *in, const unsigned char *p, size_t n) {
    EnterCriticalSection(&in->alock);
    for (size_t k = 0; k < n; k++) {
        size_t w = (in->rpos + in->rfill) % RING_BYTES;
        in->ring[w] = p[k];
        if (in->rfill < RING_BYTES) in->rfill++; else in->rpos = (in->rpos + 1) % RING_BYTES;   /* full: drop the oldest */
    }
    in->abytes += n;
    LeaveCriticalSection(&in->alock);
}

typedef struct { input_t *in; SOCKET listener; LONG gen; } audio_job;

/* Accept ffmpeg's connection and pour its sound into the input's ring buffer. */
static DWORD WINAPI audio_thread(LPVOID arg) {
    audio_job *job = (audio_job *)arg; input_t *in = job->in;
    SOCKET s = accept_one(job->listener, 8);
    closesocket(job->listener);
    if (s != INVALID_SOCKET) {
        char buf[8192];
        for (;;) {
            int n = recv(s, buf, sizeof buf, 0);
            if (n <= 0 || in->stop || in->generation != job->gen) break;
            ring_push(in, (unsigned char *)buf, (size_t)n);
        }
        closesocket(s);
    }
    free(job);
    return 0;
}

/* The ffmpeg command for a source. `kind` decides the input options; `aout` is the sound output or "". */
static void build_cmd(char *cmd, size_t cap, const input_t *in, const char *spec, int kind, int loop, const char *aout) {
    /* the card's 752x480 raster is the whole 4:3 picture (its pixels are not square): a 4:3 source fills it,
       a wider one is letterboxed to 752 x (480 * 4/3 / dar), a narrower one pillarboxed; `dar` honours the
       file's own pixel aspect, so a 720x480 DV file (sar 8:9) counts as 4:3 and fills the raster too */
    const char *vf = "scale=w='if(gt(dar,4/3),752,round(752*dar*3/4/2)*2)':h='if(gt(dar,4/3),round(480*4/3/dar/2)*2,480)',"
                     "pad=752:480:(ow-iw)/2:(oh-ih)/2,fps=30000/1001";
    char inopt[1200];
    switch (kind) {
    case SRC_URL:    _snprintf(inopt, sizeof inopt, "-fflags nobuffer -flags low_delay -rw_timeout 15000000 -i \"%s\"", spec); break;
    case SRC_DSHOW:
        if (in->adev[0]) _snprintf(inopt, sizeof inopt, "-f dshow -rtbufsize 256M -i \"video=%s:audio=%s\"", spec + 6, in->adev);
        else _snprintf(inopt, sizeof inopt, "-f dshow -rtbufsize 256M -i \"video=%s\"", spec + 6);
        break;
    case SRC_DESKTOP:
        if (!_strnicmp(spec, "window:", 7)) _snprintf(inopt, sizeof inopt, "-f gdigrab -framerate 30 -i \"title=%s\"", spec + 7);
        else _snprintf(inopt, sizeof inopt, "-f gdigrab -framerate 30 -i desktop");
        break;
    default:
        if (is_image(spec)) { _snprintf(cmd, cap, "\"%s\" -v error -i \"%s\" -frames:v 1 -vf \"%s\" -f rawvideo -pix_fmt rgba -", g_ffmpeg, spec, vf); return; }
        _snprintf(inopt, sizeof inopt, "-re %s -i \"%s\"", loop ? "-stream_loop -1" : "", spec); break;
    }
    _snprintf(cmd, cap, "\"%s\" -v error %s -map 0:v:0 -an -vf \"%s\" -f rawvideo -pix_fmt rgba -%s", g_ffmpeg, inopt, vf, aout);
}

/* Decode one source through ffmpeg until it ends or we are told to stop. Returns the frames delivered. */
static int decode_source(input_t *in, const char *spec, int kind, int loop, LONG gen, int with_audio) {
    char cmd[3072], aout[160] = "";
    HANDLE ath = NULL;
    if (kind == SRC_DESKTOP || (kind == SRC_DSHOW && !in->adev[0]) || (kind != SRC_URL && kind != SRC_DSHOW && is_image(spec))) with_audio = 0;
    if (with_audio) {
        int port = 0; SOCKET ls = local_listener(&port);
        if (ls != INVALID_SOCKET) {
            _snprintf(aout, sizeof aout, " -map 0:a:0 -vn -f s16le -ar 48000 -ac 2 tcp://127.0.0.1:%d", port);
            audio_job *job = (audio_job *)malloc(sizeof *job); job->in = in; job->listener = ls; job->gen = gen;
            ath = CreateThread(NULL, 0, audio_thread, job, 0, NULL);
        } else with_audio = 0;
    }
    build_cmd(cmd, sizeof cmd, in, spec, kind, loop, aout);
    HANDLE proc = NULL, rd = spawn_piped(cmd, 0, &proc);
    int frames = 0;
    if (rd) {
        in->process = proc;
        tc_rgba *buf = (tc_rgba *)malloc(NPIX * 4);
        for (;;) {
            size_t got = 0; DWORD n = 0;
            while (got < NPIX * 4) {
                if (!ReadFile(rd, (char *)buf + got, (DWORD)(NPIX * 4 - got), &n, NULL) || n == 0) break;
                got += n;
            }
            if (got < NPIX * 4 || in->stop || in->generation != gen) break;
            EnterCriticalSection(&in->lock);
            memcpy(in->latest, buf, NPIX * 4); in->serial++;
            LeaveCriticalSection(&in->lock);
            frames++;
            if (frames == 1 && kind != SRC_FILE) _snprintf(in->note, sizeof in->note, "%s", with_audio ? "live" : "live, no sound");
        }
        free(buf);
        TerminateProcess(proc, 0); CloseHandle(proc); CloseHandle(rd);
        in->process = NULL;
    }
    if (ath) { WaitForSingleObject(ath, 9000); CloseHandle(ath); }
    return frames;
}

/* A source with no sound track makes ffmpeg refuse the audio output: open it again without. */
static void play_source(input_t *in, const char *spec, int kind, int loop, LONG gen) {
    if (decode_source(in, spec, kind, loop, gen, 1) == 0 && !in->stop && in->generation == gen && !is_image(spec))
        decode_source(in, spec, kind, loop, gen, 0);
}

static int cmp_names(const void *a, const void *b) { return _stricmp((const char *)a, (const char *)b); }

static void play_ndi(input_t *in, const char *name, LONG gen) {
    ndi_recv *r = ndi_recv_open(name);
    if (!r) { _snprintf(in->note, sizeof in->note, "%s", ndi_available() ? "NDI: cannot connect" : "NDI runtime not installed"); return; }
    tc_rgba *buf = (tc_rgba *)malloc(NPIX * 4);
    static int16_t pcm[48000 * 2];
    int frames = 0, lost = 0;
    while (!in->stop && in->generation == gen) {
        int n = 0, t = ndi_recv_frame(r, buf, PW, PH, pcm, 48000, &n, 100);
        if (t == 1) {
            EnterCriticalSection(&in->lock); memcpy(in->latest, buf, NPIX * 4); in->serial++; LeaveCriticalSection(&in->lock);
            if (++frames == 1) _snprintf(in->note, sizeof in->note, "NDI");
        } else if (t == 2 && n > 0) ring_push(in, (const unsigned char *)pcm, (size_t)n * 4);
        else if (t < 0) { if (++lost > 20) break; }
    }
    free(buf); ndi_recv_close(r);
}

static DWORD WINAPI input_thread(LPVOID arg) {
    input_t *in = (input_t *)arg;
    while (!in->stop) {
        LONG gen = in->generation;
        char src[512]; strcpy(src, in->src);
        int kind = source_kind(src);
        if (kind == SRC_NONE) { Sleep(100); continue; }
        if (kind == SRC_FILE && GetFileAttributesA(src) == INVALID_FILE_ATTRIBUTES) { Sleep(300); continue; }
        if (kind == SRC_FOLDER) {                           /* a folder: play its files in name order, forever */
            char (*names)[MAX_PATH] = (char (*)[MAX_PATH])malloc(256 * MAX_PATH); int count = 0;
            char pat[MAX_PATH]; WIN32_FIND_DATAA fd;
            _snprintf(pat, sizeof pat, "%s\\*", src);
            HANDLE h = FindFirstFileA(pat, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && count < 256) _snprintf(names[count++], MAX_PATH, "%s\\%s", src, fd.cFileName); } while (FindNextFileA(h, &fd));
                FindClose(h);
            }
            if (!count) { free(names); Sleep(500); continue; }
            qsort(names, (size_t)count, MAX_PATH, cmp_names);
            for (int k = 0; k < count && !in->stop && in->generation == gen; k++) {
                char one[MAX_PATH]; strcpy(one, names[k]);
                play_source(in, one, SRC_FILE, count == 1 && !is_image(one), gen);
                if (is_image(one) && count > 1) for (int t = 0; t < 50 && !in->stop && in->generation == gen; t++) Sleep(100);   /* a still shows 5 s */
            }
            if (count == 1 && is_image(names[0])) while (!in->stop && in->generation == gen) Sleep(100);
            free(names);
        } else if (kind == SRC_FILE) {
            play_source(in, src, SRC_FILE, 1, gen);
            if (is_image(src)) while (!in->stop && in->generation == gen) Sleep(100);
        } else if (kind == SRC_NDI) {
            play_ndi(in, src + 4, gen);
            for (int t = 0; t < 10 && !in->stop && in->generation == gen; t++) Sleep(100);
        } else {                                            /* a live source: open it, and open it again when it drops */
            play_source(in, src, kind, 0, gen);
            if (!in->stop && in->generation == gen) { _snprintf(in->note, sizeof in->note, "reconnecting"); for (int t = 0; t < 10 && !in->stop && in->generation == gen; t++) Sleep(100); }
        }
    }
    return 0;
}

static void set_input_source(int n, const char *src) {
    input_t *in = &g_in[n];
    strncpy(in->src, src, sizeof in->src - 1); in->note[0] = 0;
    InterlockedIncrement(&in->generation);
    EnterCriticalSection(&in->alock); in->rfill = 0; LeaveCriticalSection(&in->alock);
    if (in->process) TerminateProcess(in->process, 0);
    char key[8]; _snprintf(key, sizeof key, "in%d", n + 1); ini_set(key, src);
}
static void set_input_audio(int n, const char *dev) {
    input_t *in = &g_in[n];
    strncpy(in->adev, dev, sizeof in->adev - 1);
    char key[12]; _snprintf(key, sizeof key, "in%d_audio", n + 1); ini_set(key, dev);
    if (source_kind(in->src) == SRC_DSHOW) { InterlockedIncrement(&in->generation); if (in->process) TerminateProcess(in->process, 0); }
}

/* DirectShow device names, from ffmpeg's listing: `"Name" (video)` / `(audio)` / `(none)` lines. */
static int list_dshow(char names[][128], int max, int want_audio) {
    static char text[65536];
    char cmd[1200]; _snprintf(cmd, sizeof cmd, "\"%s\" -hide_banner -list_devices true -f dshow -i dummy", g_ffmpeg);
    if (!run_collect_stderr(cmd, text, sizeof text)) return 0;
    int n = 0;
    for (char *line = strtok(text, "\r\n"); line && n < max; line = strtok(NULL, "\r\n")) {
        if (strstr(line, "Alternative name")) continue;
        char *q1 = strchr(line, '"'); char *q2 = q1 ? strchr(q1 + 1, '"') : NULL;
        if (!q1 || !q2) continue;
        int audio = strstr(q2, "(audio)") != NULL, video = strstr(q2, "(video)") || strstr(q2, "(none)");
        if ((want_audio && !audio) || (!want_audio && !video)) continue;
        *q2 = 0; strncpy(names[n], q1 + 1, 127); names[n][127] = 0; n++;
    }
    return n;
}

/* ------------------------------------------------------------------ sinks: Program to ffmpeg (record, stream) */
/* Program frames go down ffmpeg's stdin pipe; the mixed sound goes to it over a local TCP socket. ffmpeg
   takes the sound only as fast as its video encoder delivers, so the mixer never sends: it appends to a
   queue, and a sender thread feeds the socket and, at the end, drains what is left. */
#define SINK_FIFO (16u << 20)
typedef struct {
    const char *label;
    CRITICAL_SECTION lock;
    volatile LONG on, drain;
    HANDLE pipe, proc, thread;
    SOCKET listen;
    unsigned char *fifo; size_t head, fill;
    char target[600];
    unsigned frames;
    unsigned long long abytes, asent;
} sink_t;
static sink_t g_rec = { "recording" }, g_stream = { "stream" };

static void sink_queue_sound(sink_t *k, const void *data, size_t n) {
    EnterCriticalSection(&k->lock);
    if (k->on && k->fifo) {
        const unsigned char *p = (const unsigned char *)data;
        if (k->fill + n > SINK_FIFO) { size_t drop = k->fill + n - SINK_FIFO; drop += (4 - drop % 4) % 4; k->head = (k->head + drop) % SINK_FIFO; k->fill -= drop; }
        for (size_t i = 0; i < n; i++) k->fifo[(k->head + k->fill + i) % SINK_FIFO] = p[i];
        k->fill += n; k->abytes += n;
    }
    LeaveCriticalSection(&k->lock);
}

static DWORD WINAPI sink_sound_thread(LPVOID arg) {
    sink_t *k = (sink_t *)arg;
    SOCKET ls = k->listen, s = accept_one(ls, 15);
    closesocket(ls);
    if (s != INVALID_SOCKET) { int one = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one); }
    char *buf = (char *)malloc(65536);
    for (;;) {
        size_t n;
        EnterCriticalSection(&k->lock);
        n = k->fill < 65536 ? k->fill : 65536; n -= n % 4;
        for (size_t i = 0; i < n; i++) buf[i] = (char)k->fifo[(k->head + i) % SINK_FIFO];
        k->head = (k->head + n) % SINK_FIFO; k->fill -= n;
        LeaveCriticalSection(&k->lock);
        if (n) {
            if (s != INVALID_SOCKET) {
                size_t off = 0;
                while (off < n) { int w = send(s, buf + off, (int)(n - off), 0); if (w <= 0) { closesocket(s); s = INVALID_SOCKET; break; } off += (size_t)w; }
                if (s != INVALID_SOCKET) k->asent += n;
            }
        } else if (k->drain) break;
        else Sleep(5);
    }
    if (s != INVALID_SOCKET) { shutdown(s, SD_SEND); closesocket(s); }
    free(buf);
    return 0;
}

/* `tail` is everything after the two inputs: filters, codecs, format and the destination. */
static int sink_start(sink_t *k, const char *tail) {
    if (k->on) return 1;
    if (!k->fifo) { k->fifo = (unsigned char *)malloc(SINK_FIFO); InitializeCriticalSection(&k->lock); }
    int port = 0; SOCKET ls = local_listener(&port);
    if (ls == INVALID_SOCKET || !k->fifo) return 0;
    char cmd[2400];
    _snprintf(cmd, sizeof cmd, "\"%s\" -v error -y -f rawvideo -pix_fmt bgra -video_size 752x480 -framerate 30000/1001 -i - "
              "-f s16le -ar 48000 -ac 2 -i tcp://127.0.0.1:%d %s", g_ffmpeg, port, tail);
    HANDLE proc = NULL, wr = spawn_piped(cmd, 1, &proc);
    if (!wr) { closesocket(ls); return 0; }
    EnterCriticalSection(&k->lock);
    k->pipe = wr; k->proc = proc; k->listen = ls; k->frames = 0; k->head = k->fill = 0; k->abytes = k->asent = 0; k->drain = 0; k->on = 1;
    LeaveCriticalSection(&k->lock);
    k->thread = CreateThread(NULL, 0, sink_sound_thread, k, 0, NULL);
    return 1;
}

static void sink_stop(sink_t *k) {
    if (!k->on) return;
    EnterCriticalSection(&k->lock); k->on = 0; LeaveCriticalSection(&k->lock);   /* no more frames or sound are queued */
    CloseHandle(k->pipe); k->pipe = NULL;                     /* end of video: the encoder flushes and takes the rest of the sound */
    k->drain = 1;
    WaitForSingleObject(k->thread, 15000); CloseHandle(k->thread); k->thread = NULL;
    if (WaitForSingleObject(k->proc, 10000) != WAIT_OBJECT_0) TerminateProcess(k->proc, 0);
    CloseHandle(k->proc); k->proc = NULL;
}

/* Hand a composed Program frame (BGRA) to a sink; stops it when ffmpeg has gone away. */
static int sink_frame(sink_t *k, const tc_rgba *bgra) {
    if (!k->on) return 0;
    DWORD wrote = 0;
    if (WriteFile(k->pipe, bgra, (DWORD)(NPIX * 4), &wrote, NULL)) { k->frames++; return 1; }
    sink_stop(k); status("The %s stopped: ffmpeg closed its input (%s)", k->label, k->target);
    return 0;
}

static int rec_start(void) {
    CreateDirectoryA(g_recdir, NULL);
    SYSTEMTIME st; GetLocalTime(&st);
    _snprintf(g_rec.target, sizeof g_rec.target, "%s\\program-%04d%02d%02d-%02d%02d%02d.mp4", g_recdir, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    char tail[900];
    _snprintf(tail, sizeof tail, "-vf scale=640:480 -c:v libx264 -preset veryfast -tune zerolatency -crf 18 -pix_fmt yuv420p -c:a aac -b:a 160k -shortest \"%s\"", g_rec.target);
    return sink_start(&g_rec, tail);
}

static int stream_start(void) {
    const char *u = g_stream_url;
    if (!u[0]) return 0;
    strncpy(g_stream.target, u, sizeof g_stream.target - 1);
    const char *fmt = !_strnicmp(u, "rtmp", 4) ? "flv" : !_strnicmp(u, "rtsp", 4) ? "rtsp" : !_strnicmp(u, "srt", 3) || !_strnicmp(u, "udp", 3) || !_strnicmp(u, "rtp", 3) ? "mpegts" : "flv";
    char tail[1200];
    _snprintf(tail, sizeof tail, "-vf scale=960:720:flags=lanczos -c:v libx264 -preset veryfast -tune zerolatency -b:v 3000k -maxrate 3000k -bufsize 6000k -g 60 -pix_fmt yuv420p "
              "-c:a aac -b:a 160k -ar 44100 -f %s \"%s\"", fmt, u);
    return sink_start(&g_stream, tail);
}

/* ------------------------------------------------------------------ NDI out */
static ndi_send *g_ndi_out;
static tc_rgba *g_ndi_frame;
static CRITICAL_SECTION g_ndi_lock;

static void ndi_out_toggle(void) {
    EnterCriticalSection(&g_ndi_lock);
    if (g_ndi_out) { ndi_send_close(g_ndi_out); g_ndi_out = NULL; status("NDI output off"); }
    else {
        g_ndi_out = ndi_send_open("NT-Toaster Program");
        if (g_ndi_out) status("NDI output on: \"NT-Toaster Program\" (%s)", ndi_status());
        else status("NDI output could not start: %s", ndi_status());
    }
    LeaveCriticalSection(&g_ndi_lock);
}

/* ------------------------------------------------------------------ sound: the audio-follow-video mixer */
#define ABUF_FRAMES 960                 /* 20 ms */
#define ABUFS 4
static float g_gain_target[4] = { 0, 0, 0, 0 };   /* set by the engine: how much of each input Program shows */
static float g_gain[4] = { 0, 0, 0, 0 };
static volatile LONG g_audio_stop = 0;
static unsigned long long g_audio_played = 0;
static float g_peak = 0;

static DWORD WINAPI mixer_thread(LPVOID arg) {
    (void)arg;
    WAVEFORMATEX wf; memset(&wf, 0, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = 48000; wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4; wf.nAvgBytesPerSec = 48000 * 4;
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    HWAVEOUT wo;
    if (waveOutOpen(&wo, WAVE_MAPPER, &wf, (DWORD_PTR)ev, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) return 0;
    WAVEHDR hdr[ABUFS]; short *data[ABUFS];
    static short tmp[ABUF_FRAMES * 2];
    static float acc[ABUF_FRAMES * 2];
    for (int b = 0; b < ABUFS; b++) {
        data[b] = (short *)calloc(ABUF_FRAMES * 2, sizeof(short));
        memset(&hdr[b], 0, sizeof hdr[b]); hdr[b].lpData = (LPSTR)data[b]; hdr[b].dwBufferLength = ABUF_FRAMES * 4;
        waveOutPrepareHeader(wo, &hdr[b], sizeof hdr[b]); hdr[b].dwFlags |= WHDR_DONE;
    }
    while (!g_audio_stop) {
        for (int b = 0; b < ABUFS; b++) {
            if (!(hdr[b].dwFlags & WHDR_DONE)) continue;
            memset(acc, 0, sizeof acc);
            for (int n = 0; n < 4; n++) {
                input_t *in = &g_in[n];
                float g0 = g_gain[n], g1 = g_sound ? g_gain_target[n] : 0.0f;
                g_gain[n] = g1;
                if (g0 <= 0.0001f && g1 <= 0.0001f) {       /* silent input: keep its buffer short so it stays current */
                    EnterCriticalSection(&in->alock);
                    if (in->rfill > ABUF_FRAMES * 4 * 3) { size_t drop = in->rfill - ABUF_FRAMES * 4 * 3; drop -= drop % 4; in->rpos = (in->rpos + drop) % RING_BYTES; in->rfill -= drop; }
                    LeaveCriticalSection(&in->alock);
                    continue;
                }
                size_t want = ABUF_FRAMES * 4, got;
                EnterCriticalSection(&in->alock);
                if (in->rfill > ABUF_FRAMES * 4 * 6) { size_t drop = in->rfill - ABUF_FRAMES * 4 * 3; drop -= drop % 4; in->rpos = (in->rpos + drop) % RING_BYTES; in->rfill -= drop; }   /* running late: catch up */
                got = in->rfill < want ? in->rfill - in->rfill % 4 : want;
                for (size_t k = 0; k < got; k++) ((unsigned char *)tmp)[k] = in->ring[(in->rpos + k) % RING_BYTES];
                in->rpos = (in->rpos + got) % RING_BYTES; in->rfill -= got;
                LeaveCriticalSection(&in->alock);
                size_t frames = got / 4;
                for (size_t f = 0; f < frames; f++) {
                    float g = g0 + (g1 - g0) * (float)f / (float)ABUF_FRAMES;
                    acc[2 * f] += g * tmp[2 * f]; acc[2 * f + 1] += g * tmp[2 * f + 1];
                }
            }
            float peak = 0;
            for (int k = 0; k < ABUF_FRAMES * 2; k++) {
                float v = acc[k]; if (v > 32767) v = 32767; if (v < -32768) v = -32768;
                data[b][k] = (short)v; if (v < 0) v = -v; if (v > peak) peak = v;
            }
            g_peak = peak / 32768.0f;
            if (g_rec.on) sink_queue_sound(&g_rec, data[b], ABUF_FRAMES * 4);      /* the recording and the stream get the same mix */
            if (g_stream.on) sink_queue_sound(&g_stream, data[b], ABUF_FRAMES * 4);
            EnterCriticalSection(&g_ndi_lock);
            if (g_ndi_out) ndi_send_audio_s16(g_ndi_out, data[b], ABUF_FRAMES, 48000, 2);
            LeaveCriticalSection(&g_ndi_lock);
            if (g_selftest > 0) memset(data[b], 0, ABUF_FRAMES * 4);   /* unattended check: mix and meter, but stay silent */
            hdr[b].dwFlags &= ~WHDR_DONE;
            waveOutWrite(wo, &hdr[b], sizeof hdr[b]);
            g_audio_played += ABUF_FRAMES;
        }
        WaitForSingleObject(ev, 50);
    }
    waveOutReset(wo);
    for (int b = 0; b < ABUFS; b++) { waveOutUnprepareHeader(wo, &hdr[b], sizeof hdr[b]); free(data[b]); }
    waveOutClose(wo); CloseHandle(ev);
    return 0;
}

/* ------------------------------------------------------------------ grid assets */
#define MAXCELLS 288                    /* 9 pages of 32 */
typedef struct { char cell[5], label[25], file[25]; unsigned char icon[80 * 48 * 3]; int has_icon, has_script; } cell_t;
static cell_t g_cells[MAXCELLS];
static int g_ncells = 0;

/* 'NTG1' u16 count | cell[4] label[20] file[20] icon[3840] (2.0: four-colour icons)
   'NTG2' u16 count | cell[4] label[24] file[24] u8 has_icon icon[11520] (RGB icons) */
static int load_grid(const char *path) {
    g_ncells = 0; memset(g_cells, 0, sizeof g_cells);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char head[6];
    if (fread(head, 1, 6, f) != 6 || (memcmp(head, "NTG1", 4) && memcmp(head, "NTG2", 4))) { fclose(f); return 0; }
    int v2 = head[3] == '2', n = head[4] | (head[5] << 8);
    static unsigned char raw[11520];
    for (int k = 0; k < n && k < MAXCELLS; k++) {
        cell_t *c = &g_cells[k];
        if (v2) {
            unsigned char rec[4 + 24 + 24 + 1];
            if (fread(rec, 1, sizeof rec, f) != sizeof rec || fread(raw, 1, 11520, f) != 11520) break;
            memcpy(c->cell, rec, 4); memcpy(c->label, rec + 4, 24); memcpy(c->file, rec + 28, 24); c->has_icon = rec[52];
            for (int i = 0; i < 3840; i++) { c->icon[3 * i] = raw[3 * i + 2]; c->icon[3 * i + 1] = raw[3 * i + 1]; c->icon[3 * i + 2] = raw[3 * i]; }   /* RGB -> BGR */
        } else {
            static const unsigned char grey[4] = { 0, 96, 170, 255 };
            unsigned char rec[4 + 20 + 20];
            if (fread(rec, 1, sizeof rec, f) != sizeof rec || fread(raw, 1, 3840, f) != 3840) break;
            memcpy(c->cell, rec, 4); memcpy(c->label, rec + 4, 20); memcpy(c->file, rec + 24, 20); c->has_icon = 1;
            for (int i = 0; i < 3840; i++) c->icon[3 * i] = c->icon[3 * i + 1] = c->icon[3 * i + 2] = grey[raw[i] & 3];
        }
        g_ncells = k + 1;
    }
    fclose(f);
    return g_ncells;
}

static int find_script(const char *cell, char speed, char *out) {
    char pat[MAX_PATH]; WIN32_FIND_DATAA fd;
    _snprintf(pat, sizeof pat, "%s\\%s_*.%c.fxs", g_scripts, cell, speed);
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    if (out) _snprintf(out, MAX_PATH, "%s\\%s", g_scripts, fd.cFileName);
    FindClose(h);
    return 1;
}

static void scan_scripts(void) {
    for (int k = 0; k < g_ncells; k++)
        g_cells[k].has_script = find_script(g_cells[k].cell, 'F', NULL) || find_script(g_cells[k].cell, 'M', NULL) || find_script(g_cells[k].cell, 'S', NULL) || find_script(g_cells[k].cell, 'D', NULL);
}

/* The integer value of "key": <number or "number"> in a script's meta JSON, or `def`. */
static int meta_int(const char *meta, const char *key, int def) {
    char pat[48]; _snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = meta ? strstr(meta, pat) : NULL;
    if (!p) return def;
    p += strlen(pat);
    while (*p == ' ' || *p == ':' || *p == '"') p++;
    return atoi(p);
}

/* ------------------------------------------------------------------ the switcher engine */
static tc_card *g_card;
static tc_rgba *g_inpic[4]; static unsigned g_inserial[4];
static int g_main = 1, g_prev = 2;           /* sources on the Program and Preview buses: 1..4 inputs, BUS_BKG */
static int g_burst = 4;                      /* idle fields that still carry the bus header burst */
static tc_fx *g_cut; static int g_cutpos = 0;/* 4000 card: the recorded bus-change fields, and where we are in them */
static int g_page = 0, g_sel = -1;           /* grid page, selected cell index or -1 */
static char g_speed = 'M';
static tc_fx *g_fx; static int g_fxpos = -1; /* script for AUTO, next field (or -1 = idle) */
static tc_fx *g_tfx;                         /* script for the T-bar (the slowest recording) */
static int g_tcur = -1;                      /* T-bar: field of g_tfx currently shown, or -1 = bar at rest */
static double g_tbar = 0;                    /* T-bar position 0 (top, Program) .. 1 (bottom, done) */
static int g_dragging = 0;
static tc_fx *g_run; static int g_run_first = 0;   /* the script a transition is playing (g_fx or g_tfx) */
typedef struct { int start, period, end; } hold_t;   /* a holding effect: fields [start, start+period) repeat until released; the off part starts at `end` */
static hold_t g_hold; static int g_holding = 0, g_release = 0;
static unsigned g_fields = 0, g_frames = 0;
static tc_rgba *g_show_prog, *g_show_prev;   /* BGRA copies for the screen */
static tc_rgba *g_show_in[4];

static hold_t hold_of(const tc_fx *fx) {
    hold_t h = { 0, 0, 0 };
    if (!fx) return h;
    const char *m = tc_fx_meta(fx);
    h.period = meta_int(m, "hold_period", 0); h.start = meta_int(m, "hold_start", 0); h.end = meta_int(m, "hold_end", 0);
    if (h.period <= 0 || h.start < 0 || h.end <= h.start || h.end > tc_fx_fields(fx)) h.period = 0;
    return h;
}

/* One idle field. Original card: as the Switcher 2.0 sends it, optionally with the six-line header burst
   (plain cut: CDS = Cd, Program = Main source, Preview = Preview source) and address headers on the other
   picture lines. 4000 card: the recorded bus-change fields of the Switcher 3.1, then its steady idle fields. */
static int idle_field(int with_burst) {
    if (g_gen == 1 && g_cut && tc_fx_fields(g_cut) >= 2) {
        int n = tc_fx_fields(g_cut);
        int k = g_cutpos < n ? g_cutpos : n - 2 + ((g_cutpos - n) & 1);
        if (g_cutpos < n + 2) g_cutpos++; else g_cutpos = n + ((g_cutpos - n + 1) & 1);
        return tc_fx_play_field(g_cut, k, g_card, g_main, g_prev);
    }
    static tc_rgba line[TC_LINE_PIXELS];
    tc_rgba bg = g_gen ? tc_rgba_make(0x60, 0x60, 0x60) : tc_rgba_make(0x77, 0x77, 0x66);
    for (int p = 0; p < TC_LINE_PIXELS; p++) line[p] = bg;
    int am = g_main - 1, pv = g_prev - 1;
    tc_header burst[6] = {
        { 0x8F00, 0x7400, 0x0000, 0x0F00 }, { 0x9F00, 0xFF00, 0x1700, 0x0F00 },
        { (uint16_t)(0xA000 | (am << 8)), 0xF000, (uint16_t)(0x2000 | (am << 8)), 0x0F00 },
        { 0x4C00, (uint16_t)(0xF000 | (pv << 8)), 0x3800, 0x0F00 },
        { 0xB000, 0xF800, 0x4800, 0x0F00 }, { 0x8F00, 0x7500, 0x5100, 0x0F00 } };
    for (int vpos = 20; vpos < 305; vpos++) {
        int row = vpos - 21;
        tc_header h = { 0, 0, 0, 0 };
        if (row >= 0 && row < 241) {
            if (with_burst && row < 6) h = burst[row];
            else { h.r = 0xF000; h.g = 0x7000; h.b = (uint16_t)((row & 15) << 12); h.i = (uint16_t)((row >> 4) << 12); }
        }
        tc_card_line(g_card, vpos, h, line);
    }
    return tc_card_end_field(g_card);
}

static void request_cut(void) { g_burst = 4; g_cutpos = 0; }

/* Put the card back on plain Program at once (the T-bar was pulled back or let go at the top). */
static int back_to_program(void) {
    int done = 0, n = (g_gen == 1 && g_cut) ? 16 : 2;
    request_cut();
    for (int k = 0; k < n; k++) done |= idle_field(1) == 1;
    g_burst = 2;
    return done;
}

static void to_bgra(tc_rgba *dst, const tc_rgba *src) {
    for (size_t i = 0; i < NPIX; i++) { tc_rgba p = src[i]; dst[i] = (p & 0xFF00FF00u) | ((p & 0xFF) << 16) | ((p >> 16) & 0xFF); }
}

/* Find the script of a cell at the wanted speed, or the nearest recorded speed. Returns the speed used, or 0. */
static char script_for(const char *cell, char want, char *path) {
    const char *order = want == 'S' ? "SMFD" : want == 'M' ? "MDSF" : "FMDS";
    for (int k = 0; k < 4; k++) if (find_script(cell, order[k], path)) return order[k];
    return 0;
}

static int busy(void) { return g_fxpos >= 0 || g_tcur >= 0; }

static void load_selected(void) {
    if (g_fx) { tc_fx_free(g_fx); g_fx = NULL; }
    if (g_tfx) { tc_fx_free(g_tfx); g_tfx = NULL; }
    if (g_sel < 0) return;
    const cell_t *c = &g_cells[g_sel];
    char path[MAX_PATH]; char sp = script_for(c->cell, g_speed, path);
    if (!sp) { status("%s  %s: not captured yet", c->cell, c->label); return; }
    g_fx = tc_fx_load_file(path);
    if (!g_fx) { status("%s: cannot load %s", c->cell, path); return; }
    if (script_for(c->cell, 'S', path)) g_tfx = tc_fx_load_file(path);        /* the T-bar scrubs the slowest recording */
    int run = tc_fx_fields(g_fx) - tc_fx_select_fields(g_fx);
    hold_t h = hold_of(g_fx);
    status("%s  %s   speed %c%s   %d fields (%.1f s)%s", c->cell, c->label, g_speed,
           sp == g_speed ? "" : sp == 'S' ? " (playing the slow recording)" : sp == 'M' ? " (playing the medium recording)" : sp == 'F' ? " (playing the fast recording)" : " (playing the recording at the effect's own speed)",
           run, run / 59.94, h.period ? "   holds until AUTO again" : "");
}

/* Selecting an effect resets the speed to the effect's own default, as the Switcher does. */
static void select_cell(int idx) {
    if (busy()) return;                             /* not during a transition */
    g_sel = idx;
    if (idx >= 0) {
        char path[MAX_PATH]; int def = 99;
        const char *order = "MDSF";
        for (int k = 0; k < 4 && def == 99; k++)
            if (find_script(g_cells[idx].cell, order[k], path)) { tc_fx *t = tc_fx_load_file(path); if (t) { def = tc_fx_default_speed(t); tc_fx_free(t); } }
        g_speed = def == -1 ? 'S' : def == 1 ? 'F' : 'M';
    }
    load_selected();
}

static void swap_buses(void) { int t = g_main; g_main = g_prev; g_prev = t; request_cut(); }

/* After an effect: did it swap the buses? The card's A bus tells (DVE effects park it on a framestore: swap). */
static void after_effect(void) {
    int am = (int)tc_am(tc_card_regs(g_card));
    if (am == g_main - 1) request_cut(); else swap_buses();
    g_tbar = 0;
}

static void do_take(void) { if (busy()) return; swap_buses(); }
static void do_auto(void) {
    if (g_fxpos >= 0) { if (g_holding) g_release = 1; return; }         /* AUTO again takes a holding effect off */
    if (g_tcur >= 0 && g_tfx) {                     /* the bar is part-way: finish from where it stands */
        g_run = g_tfx; g_run_first = tc_fx_select_fields(g_tfx); g_fxpos = g_tcur + 1; g_tcur = -1; g_dragging = 0; g_hold.period = 0; return;
    }
    if (!g_fx) { do_take(); return; }
    g_run = g_fx; g_run_first = tc_fx_select_fields(g_fx); g_fxpos = g_run_first; g_hold = hold_of(g_fx); g_holding = 0; g_release = 0;
}
static void set_bus(int which, int source) {
    if (busy()) return;
    if (which == 0) g_main = source; else g_prev = source;
    request_cut();
}
static void set_speed(char s) { if (busy()) return; g_speed = s; load_selected(); }

/* ---- the framestores: FREEZE grabs Program into DV1 and puts DV1 on Program; the banks load from and save
   to the Toaster's own framestore files (both forms, see tc_fsfile.h) */
static int g_frozen = 0, g_unfreeze_to = 1;        /* FREEZE lit; where Program goes when it is pressed again */
static char g_fsname[2][80] = { "", "" };           /* the file each bank was loaded from or saved to, for the status */
static char g_dvfile[2][MAX_PATH];                  /* --dv1 / --dv2 and the ini: framestore files loaded at start */
static void do_freeze(void) {
    if (busy()) return;
    if (g_frozen && g_main == BUS_DV1) { g_frozen = 0; set_bus(0, g_unfreeze_to); status("FREEZE off: Program back on %s", g_unfreeze_to == BUS_BKG ? "the background" : g_unfreeze_to == BUS_DV2 ? "DV2" : "an input"); return; }
    tc_fs_grab(tc_card_banks(g_card), 0, tc_card_program(g_card));
    g_unfreeze_to = g_main; g_frozen = 1; strcpy(g_fsname[0], "(frozen Program)");
    set_bus(0, BUS_DV1);
    status("FREEZE: Program grabbed into DV1 and put on Program. FREEZE again puts the old source back.");
}
static int fs_load_file(int bank, const char *path, int say) {
    tc_fsfile_info info; int r = tc_fsfile_load(path, tc_card_banks(g_card), bank, &info);
    const char *nm = strrchr(path, '\\'); nm = nm ? nm + 1 : path;
    if (r) { status("%s: %s", nm, r == -1 ? "cannot read the file" : r == -2 ? "not an IFF framestore (FORM ILBM or ACBM with a PLTP chunk)" : r == -3 ? "not a Toaster framestore geometry (752x480x16 or 736x241x32)" : "bad or short picture data"); return r; }
    strncpy(g_fsname[bank], nm, 79); g_fsname[bank][79] = 0;
    if (bank == 0) g_frozen = 0;
    if (say) status("DV%d: %s  (%s%s%s%s)", bank + 1, nm, tc_fsfile_form_name(info.form), info.compressed ? ", packed" : "", info.name[0] ? ", named " : "", info.name[0] ? info.name : "");
    if (say) { char key[8]; _snprintf(key, sizeof key, "dv%d", bank + 1); ini_set(key, path); }   /* chosen in the dialog: remembered for next time */
    request_cut();
    return 0;
}
static void fs_load(HWND hwnd, int bank) {
    char buf[600] = ""; OPENFILENAMEA o; memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o; o.hwndOwner = hwnd; o.lpstrFile = buf; o.nMaxFile = sizeof buf; o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    o.lpstrFilter = "Toaster framestores (all forms)\0*.*\0"; o.lpstrTitle = bank ? "Load a framestore into DV2" : "Load a framestore into DV1";
    if (!GetOpenFileNameA(&o)) return;
    fs_load_file(bank, buf, 1);
}
static void fs_save(HWND hwnd, int bank) {
    char buf[600]; _snprintf(buf, sizeof buf, "%03d.FS.%s", 1 + bank, g_fsname[bank][0] && g_fsname[bank][0] != '(' ? g_fsname[bank] + (strlen(g_fsname[bank]) > 7 && g_fsname[bank][3] == '.' && g_fsname[bank][6] == '.' ? 7 : 0) : "NT-Toaster");
    OPENFILENAMEA o; memset(&o, 0, sizeof o);
    o.lStructSize = sizeof o; o.hwndOwner = hwnd; o.lpstrFile = buf; o.nMaxFile = sizeof buf; o.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY;
    o.lpstrFilter = "Toaster 2.0 / 4000 framestore (FORM ILBM 752x480)\0*.*\0Toaster 1.0 framestore (FORM ACBM 736x241)\0*.*\0";
    o.nFilterIndex = 1; o.lpstrTitle = bank ? "Save DV2 as a framestore file" : "Save DV1 as a framestore file";
    if (!GetSaveFileNameA(&o)) return;
    int form = o.nFilterIndex == 2 ? TC_FSFILE_10 : TC_FSFILE_20;
    const char *nm = strrchr(buf, '\\'); nm = nm ? nm + 1 : buf;
    char name[80]; strncpy(name, nm, 79); name[79] = 0; { char *dot = strrchr(name, '.'); if (dot && dot != name && strlen(dot) <= 4) *dot = 0; }
    if (tc_fsfile_save(buf, tc_card_banks(g_card), bank, form, strlen(name) > 7 && name[3] == '.' && name[6] == '.' ? name + 7 : name)) { status("%s: could not write the file", nm); return; }
    strncpy(g_fsname[bank], nm, 79); g_fsname[bank][79] = 0;
    status("DV%d saved as %s  (%s)", bank + 1, nm, tc_fsfile_form_name(form));
}
/* right-click on DV1 / DV2: load or save that bank */
static void fs_menu(HWND hwnd, int bank, int x, int y) {
    HMENU m = CreatePopupMenu(); char t[120];
    _snprintf(t, sizeof t, "&Load a framestore file into DV%d...", bank + 1); AppendMenuA(m, MF_STRING, 1, t);
    _snprintf(t, sizeof t, "&Save DV%d as a framestore file...", bank + 1); AppendMenuA(m, MF_STRING, 2, t);
    if (g_fsname[bank][0]) { AppendMenuA(m, MF_SEPARATOR, 0, NULL); _snprintf(t, sizeof t, "DV%d holds %s", bank + 1, g_fsname[bank]); AppendMenuA(m, MF_STRING | MF_GRAYED, 0, t); }
    POINT pt = { x, y }; ClientToScreen(hwnd, &pt);
    int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, hwnd, NULL); DestroyMenu(m);
    if (id == 1) fs_load(hwnd, bank); else if (id == 2) fs_save(hwnd, bank);
}

static int asset_path(const char *name, char *out) {
    _snprintf(out, MAX_PATH, "%s\\%s", g_exedir, name);
    if (GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES) return 1;
    _snprintf(out, MAX_PATH, "%s\\..\\%s", g_exedir, name);
    return GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES;
}

/* Choose the card: 0 = the original Toaster with the 2.0 effects, 1 = the Toaster 4000 with the 3.1 effects. */
static void set_card(int gen) {
    skin_for_card(gen);
    if (busy()) return;
    if (g_fx) { tc_fx_free(g_fx); g_fx = NULL; }
    if (g_tfx) { tc_fx_free(g_tfx); g_tfx = NULL; }
    if (g_cut) { tc_fx_free(g_cut); g_cut = NULL; }
    g_sel = -1; g_page = 0; g_gen = gen ? 1 : 0; g_speed = 'M';
    if (g_card) tc_card_destroy(g_card);
    g_card = tc_card_create(g_gen ? TC_4000 : TC_ORIGINAL);
    for (int n = 0; n < 4; n++) tc_card_set_input(g_card, n, g_inpic[n]);
    _snprintf(g_scripts, sizeof g_scripts, "%s\\%s", g_scripts_root, g_gen ? "3.1" : "2.0");
    char path[MAX_PATH];
    int cells = asset_path(g_gen ? "grid31.dat" : "grid20.dat", path) ? load_grid(path) : 0;
    if (!cells) g_ncells = 0;
    scan_scripts();
    if (g_gen) { _snprintf(path, sizeof path, "%s\\_cut.fxs", g_scripts); g_cut = tc_fx_load_file(path); }
    request_cut();
    int have = 0; for (int k = 0; k < g_ncells; k++) have += g_cells[k].has_script;
    if (!cells) status("%s: no grid file (%s) yet", g_gen ? "Toaster 4000 card" : "Original card", g_gen ? "grid31.dat" : "grid20.dat");
    else status("%s: %d of %d effects captured%s", g_gen ? "Toaster 4000 card, Toaster 3.1 effects" : "Original card, Toaster 2.0 effects", have, g_ncells,
                (g_gen && !g_cut) ? " (no bus-change recording: cuts use the 2.0 header burst)" : "");
}

/* T-bar: field of the scrub script for a bar position. */
static int tbar_field(double t) {
    int a = tc_fx_select_fields(g_tfx), b = tc_fx_fields(g_tfx) - 1;
    int k = a + (int)(t * (b - a) + 0.5);
    return k < a ? a : k > b ? b : k;
}

/* Run one field of the engine; returns 1 when a frame was composed. */
static int engine_field(void) {
    for (int n = 0; n < 4; n++) {                   /* hand new input frames to the card */
        input_t *in = &g_in[n];
        if (in->serial != g_inserial[n]) {
            EnterCriticalSection(&in->lock);
            memcpy(g_inpic[n], in->latest, NPIX * 4); g_inserial[n] = in->serial;
            LeaveCriticalSection(&in->lock);
            to_bgra(g_show_in[n], g_inpic[n]);
        }
    }
    int done = 0; double progress = 0;
    if (g_fxpos >= 0 && g_run) {                    /* AUTO: the transition plays at its recorded rate */
        int n = tc_fx_fields(g_run);
        if (g_hold.period) {                        /* a holding effect: repeat its hold until AUTO comes again */
            if (g_fxpos == g_hold.start + g_hold.period) {
                g_holding = 1;
                if (g_release && ((g_hold.end - g_hold.start) % g_hold.period) == 0) { g_fxpos = g_hold.end; g_holding = 0; g_hold.period = 0; }
                else g_fxpos = g_hold.start;
            } else if (g_holding && g_release && g_fxpos == g_hold.start + (g_hold.end - g_hold.start) % g_hold.period) {
                g_fxpos = g_hold.end; g_holding = 0; g_hold.period = 0;
            }
        }
        done = tc_fx_play_field(g_run, g_fxpos++, g_card, g_main, g_prev) == 1;
        progress = g_hold.period ? 0.0 : (double)(g_fxpos - g_run_first) / (double)(n - g_run_first > 0 ? n - g_run_first : 1);
        if (g_fxpos >= n) { g_fxpos = -1; g_run = NULL; g_holding = 0; after_effect(); progress = 0; }
    } else if (g_tfx && (g_dragging || g_tcur >= 0)) {   /* T-bar: follow the bar through the slow recording */
        int a = tc_fx_select_fields(g_tfx), last = tc_fx_fields(g_tfx) - 1;
        int target = tbar_field(g_tbar);
        if (!g_dragging && g_tbar >= 0.999) {            /* released at the bottom: the transition is complete */
            for (int k = g_tcur + 1; k <= last; k++) done |= tc_fx_play_field(g_tfx, k, g_card, g_main, g_prev) == 1;
            g_tcur = -1; after_effect();
        } else if (!g_dragging && g_tbar <= 0.001) {     /* released at the top: back to Program */
            g_tcur = -1; done = back_to_program();
        } else {
            if (g_tcur < 0) g_tcur = a - 1;
            if (target < g_tcur) { back_to_program(); g_tcur = a - 1; }     /* pulled back: start over from Program and run forward again */
            if (target > g_tcur) { for (int k = g_tcur + 1; k <= target; k++) done |= tc_fx_play_field(g_tfx, k, g_card, g_main, g_prev) == 1; g_tcur = target; }
            else done = tc_fx_play_field(g_tfx, g_tcur < a ? a : g_tcur, g_card, g_main, g_prev) == 1;   /* hold */
            progress = g_tbar;
        }
    } else {
        done = idle_field(g_burst > 0) == 1;
        if (g_burst > 0) g_burst--;
    }
    for (int n = 0; n < 4; n++) g_gain_target[n] = 0;   /* sound follows Program: a transition crossfades it, or (hold) it cuts when the buses swap */
    { double pa = g_hold_sound ? 0.0 : progress;
      if (g_main <= 4) g_gain_target[g_main - 1] += (float)(1.0 - pa);
      if (g_prev <= 4) g_gain_target[g_prev - 1] += (float)pa; }
    g_fields++;
    if (done) {
        to_bgra(g_show_prog, tc_card_program(g_card)); to_bgra(g_show_prev, tc_card_preview(g_card)); g_frames++;
        EnterCriticalSection(&g_ndi_lock);
        if (g_ndi_out) ndi_send_video_bgra(g_ndi_out, g_show_prog, PW, PH, 30000, 1001);
        LeaveCriticalSection(&g_ndi_lock);
    }
    if ((g_fields & 1) == 0) {                      /* the sinks run at real time: one frame per two fields */
        if (g_rec.on) sink_frame(&g_rec, g_show_prog);
        if (g_stream.on) sink_frame(&g_stream, g_show_prog);
    }
    return done;
}

/* ------------------------------------------------------------------ the skin */
/* Pieces cut from the user's own Switcher screen by skin/mkskin31.py: buttons lit and unlit, the T-bar,
   every crouton of every grid page, and the letters of the Toaster's small-capitals font. */
typedef struct { char name[32]; int w, h; unsigned char *rgb; } piece_t;
static piece_t *g_pieces; static int g_npieces;

static void free_skin(void) {
    for (int k = 0; k < g_npieces; k++) free(g_pieces[k].rgb);
    free(g_pieces); g_pieces = NULL; g_npieces = 0;
}
static int load_skin(const char *path) {
    free_skin();
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char head[6];
    if (fread(head, 1, 6, f) != 6 || memcmp(head, "NTS1", 4)) { fclose(f); return 0; }
    int n = head[4] | (head[5] << 8);
    g_pieces = (piece_t *)calloc((size_t)n, sizeof(piece_t)); g_npieces = 0;
    for (int k = 0; k < n; k++) {
        unsigned char rec[36];
        if (fread(rec, 1, 36, f) != 36) break;
        piece_t *p = &g_pieces[k];
        memcpy(p->name, rec, 32); p->w = rec[32] | (rec[33] << 8); p->h = rec[34] | (rec[35] << 8);
        p->rgb = (unsigned char *)malloc((size_t)p->w * p->h * 3);
        if (fread(p->rgb, 1, (size_t)p->w * p->h * 3, f) != (size_t)p->w * p->h * 3) break;
        g_npieces = k + 1;
    }
    fclose(f);
    return g_npieces;
}
static const piece_t *piece(const char *name) {
    for (int k = 0; k < g_npieces; k++) if (!strcmp(g_pieces[k].name, name)) return &g_pieces[k];
    return NULL;
}
static int asset_path(const char *name, char *out);
static uint32_t g_litmap[16][2]; static int g_nlit;   /* the skin's lit recolouring: source colour -> lit colour */
static uint32_t g_bg = 0xFF626060u;                   /* the skin's background grey */
static uint32_t rgb_to_bgra(const unsigned char *p);
static void skin_for_card(int gen) {
    char sk[MAX_PATH];
    if (asset_path(gen ? "skin31.dat" : "skin20.dat", sk)) load_skin(sk); else free_skin();
    g_nlit = 0; g_bg = 0xFF626060u;
    const piece_t *m = piece("litmap"), *bg = piece("pal_bg");
    if (m && m->h == 2) for (int k = 0; k < m->w && k < 16; k++) { g_litmap[k][0] = rgb_to_bgra(m->rgb + k * 3); g_litmap[k][1] = rgb_to_bgra(m->rgb + ((size_t)m->w + k) * 3); g_nlit = k + 1; }
    if (bg) g_bg = rgb_to_bgra(bg->rgb);
}

/* ------------------------------------------------------------------ the panel */
/* The control panel is the Toaster 4000 Switcher's own screen, 716x484: a native picture of it is the
   background, and the live parts (the grid, the tabs, the bus buttons, TAKE / AUTO / speed, the T-bar) are
   drawn over it on the Toaster's own pixel grid. The whole panel is then enlarged by a whole number
   (1x or 2x), never filtered, so every pixel stays as the Switcher drew it. Controls NT-Toaster has no use
   for yet (SETUP, DV1-3, FREEZE, GRAPHICS, SUPERIMPOSE) stay on the panel and say what they are when
   clicked; the controls the Toaster never had live in the menu bar and under the Program monitor. */
#define PANEL_W 716
#define PANEL_H 484
static int g_scale = 1;                      /* whole-number enlargement of the panel */
/* The Toaster's 752x480 raster fills a 4:3 picture, so on a monitor every row is (752/480) / (4/3) = 1.175
   times taller than it is wide, and the Switcher's 716x484 screen stands 569 rows tall. The TV aspect shows
   it that way (as Copperline's "tv" pixel aspect does), each output row a linear blend of the two source
   rows it covers; the columns stay 1:1 so nothing is softened sideways. "Square" shows the pixels as the
   Toaster held them. */
static uint32_t *g_pbits;                    /* the panel's pixels (BGRA DIB section) */
static int g_tv = 1;
#define TV_H 569
static int panel_hpx(void) { return (g_tv ? TV_H : PANEL_H) * g_scale; }
static HDC g_tvdc; static HBITMAP g_tvbmp; static uint32_t *g_tvbits;
static void resample_tv(void) {
    for (int j = 0; j < TV_H; j++) {
        double sy = (j + 0.5) * PANEL_H / (double)TV_H - 0.5; if (sy < 0) sy = 0;
        int y0 = (int)sy; if (y0 > PANEL_H - 1) y0 = PANEL_H - 1;
        int y1 = y0 + 1 < PANEL_H ? y0 + 1 : y0, f = (int)((sy - y0) * 256 + 0.5);
        const uint32_t *a = g_pbits + (size_t)y0 * PANEL_W, *b = g_pbits + (size_t)y1 * PANEL_W; uint32_t *o = g_tvbits + (size_t)j * PANEL_W;
        if (f == 0 || y0 == y1) { memcpy(o, a, PANEL_W * 4); continue; }
        for (int i = 0; i < PANEL_W; i++) {
            uint32_t p = a[i], q = b[i];
            uint32_t r = (((p >> 16) & 255) * (256 - f) + ((q >> 16) & 255) * f) >> 8, g = (((p >> 8) & 255) * (256 - f) + ((q >> 8) & 255) * f) >> 8, bl = ((p & 255) * (256 - f) + (q & 255) * f) >> 8;
            o[i] = 0xFF000000u | (r << 16) | (g << 8) | bl;
        }
    }
}
static HDC g_pdc; static HBITMAP g_pbmp;
static int g_px = 12, g_py = 12;             /* where the panel sits in the window */
static HFONT g_font, g_small, g_big, g_pfont;
#define C_BG     0xFF626060u
#define C_FACE   0xFF909290u
#define C_LIGHT  0xFFD2D2D0u
#define C_DARK   0xFF303030u
#define C_DARK2  0xFF505250u
#define C_BLACK  0xFF000000u
#define C_LIT    0xFFF2E070u
#define C_LIT2   0xFFC2B270u
#define C_TEXT   0xFFF0F0E8u
static uint32_t rgb_to_bgra(const unsigned char *p) { return 0xFF000000u | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2]; }

static void p_fill(int x, int y, int w, int h, uint32_t c) {
    for (int j = y; j < y + h; j++) { if (j < 0 || j >= PANEL_H) continue; for (int i = x; i < x + w; i++) if (i >= 0 && i < PANEL_W) g_pbits[j * PANEL_W + i] = c; }
}
/* lit = the Switcher's highlight recolouring; dim = faded towards the background (an effect not captured yet) */
enum { BL_OPAQUE, BL_INK, BL_LIT, BL_DIM, BL_LITFACE };   /* LITFACE: lit, but the background around the piece stays */
static uint32_t lit_colour(uint32_t c) {
    if (g_nlit) { for (int k = 0; k < g_nlit; k++) if (g_litmap[k][0] == c) return g_litmap[k][1]; return c; }
    switch (c) { case C_LIGHT: return C_LIT; case C_FACE: return C_LIT2; case C_BG: return C_DARK2; case C_BLACK: return C_DARK; default: return c; }
}
static uint32_t dim_colour(uint32_t c) {
    unsigned r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255, br = (g_bg >> 16) & 255, bg = (g_bg >> 8) & 255, bb = g_bg & 255;
    return 0xFF000000u | ((r * 2 + br * 3) / 5 << 16) | ((g * 2 + bg * 3) / 5 << 8) | ((b * 2 + bb * 3) / 5);
}
static void p_relight(int x, int y, int w, int h) {
    for (int j = 0; j < h; j++) { int yy = y + j; if (yy < 0 || yy >= PANEL_H) continue;
        for (int i = 0; i < w; i++) { int xx = x + i; if (xx < 0 || xx >= PANEL_W) continue; g_pbits[yy * PANEL_W + xx] = lit_colour(g_pbits[yy * PANEL_W + xx]); } }
}
static void p_blit(const piece_t *p, int x, int y, int mode) {
    if (!p) return;
    for (int j = 0; j < p->h; j++) {
        int yy = y + j; if (yy < 0 || yy >= PANEL_H) continue;
        for (int i = 0; i < p->w; i++) {
            int xx = x + i; if (xx < 0 || xx >= PANEL_W) continue;
            uint32_t c = rgb_to_bgra(p->rgb + ((size_t)j * p->w + i) * 3);
            if (mode == BL_INK) { if (c != C_BLACK && c != C_DARK) continue; }
            else if (mode == BL_LIT || (mode == BL_LITFACE && c != g_bg)) c = lit_colour(c);
            else if (mode == BL_DIM) c = dim_colour(c);
            g_pbits[yy * PANEL_W + xx] = c;
        }
    }
}
/* a button face of any size in the panel's style (the fallback when the skin is missing) */
static void p_button(int x, int y, int w, int h, int lit) {
    uint32_t face = lit ? C_LIT2 : C_FACE, light = lit ? C_LIT : C_LIGHT;
    p_fill(x, y, w, h, C_BG);
    p_fill(x, y, w - 2, 1, C_DARK2); p_fill(x, y, 1, h - 2, C_DARK2);          /* outer dark line */
    p_fill(x + 1, y + 1, w - 3, 1, C_BG); p_fill(x + 1, y + 1, 1, h - 3, C_BG);
    p_fill(x + 2, y + 2, w - 5, 2, light); p_fill(x + 2, y + 2, 2, h - 5, light);
    p_fill(x + 4, y + 4, w - 7, h - 7, face);
    p_fill(x + w - 3, y + 2, 1, h - 4, C_BG); p_fill(x + 2, y + h - 3, w - 4, 1, C_BG);
    p_fill(x + w - 1, y, 1, h, C_DARK); p_fill(x, y + h - 1, w, 1, C_DARK);
}
/* text in the Toaster's small capitals (ink only, so it sits on anything); returns the width */
static int p_textw(const char *s) {
    int w = 0; char nm[16];
    for (; *s; s++) {
        if (*s == ' ') { w += 5; continue; }
        _snprintf(nm, sizeof nm, "f_s_%c", toupper((unsigned char)*s));
        const piece_t *p = piece(nm); w += p ? p->w : 8;
    }
    return w;
}
static void p_text(int x, int y, const char *s) {
    char nm[16]; char fallback[2] = { 0, 0 };
    for (; *s; s++) {
        if (*s == ' ') { x += 5; continue; }
        _snprintf(nm, sizeof nm, "f_s_%c", toupper((unsigned char)*s));
        const piece_t *p = piece(nm);
        if (p) { p_blit(p, x, y, BL_INK); x += p->w; }
        else {                                            /* no such letter on the panel: a plain glyph, no antialiasing (the panel is enlarged later) */
            GdiFlush(); HGDIOBJ of = SelectObject(g_pdc, g_pfont); SetBkMode(g_pdc, TRANSPARENT); SetTextColor(g_pdc, RGB(0, 0, 0));
            fallback[0] = *s; TextOutA(g_pdc, x, y - 1, fallback, 1); SelectObject(g_pdc, of); GdiFlush(); x += 8;
        }
    }
}
static void p_text_centred(int x, int y, int w, const char *s) { p_text(x + (w - p_textw(s)) / 2, y, s); }
/* a section header as on the panel: -NAME- with a line out to the right (fallback drawing) */
static void p_header(int x, int y, int w, const char *s) {
    p_fill(x, y + 6, 4, 2, C_DARK); int tw = p_textw(s); p_text(x + 6, y, s);
    p_fill(x + 8 + tw, y + 6, w - tw - 8, 2, C_DARK);
}

/* hit areas, in panel pixels */
enum { H_NONE, H_CELL, H_TAB, H_BUSP, H_BUSV, H_TAKE, H_AUTO, H_SPD, H_TBAR, H_DEAD, H_FREEZE, H_FSLOAD, H_FSSAVE };
typedef struct { RECT r; int kind, arg; } hit_t;
static hit_t g_hits[96]; static int g_nhits;
static void hit_add(int x, int y, int w, int h, int kind, int arg) { if (g_nhits < 96) { SetRect(&g_hits[g_nhits].r, x, y, x + w, y + h); g_hits[g_nhits].kind = kind; g_hits[g_nhits].arg = arg; g_nhits++; } }

/* The Switcher's controls that NT-Toaster cannot do yet. They stay on the panel, as inactive buttons,
   and explain themselves when clicked or hovered. Positions measured on the real screens. */
typedef struct { int x, y, w, h; const char *name, *what; } dead_t;
static const dead_t g_dead31[] = {
    { 60, 246, 90, 20, "SETUP", "the Switcher's configuration screen. NT-Toaster's settings are in the menus and in nt-toaster.ini." },
    { 348, 298, 48, 32, "DV3", "the third framestore bus. NT-Toaster has the card's two banks, DV1 and DV2." },
    { 348, 360, 48, 32, "DV3", "the third framestore bus. NT-Toaster has the card's two banks, DV1 and DV2." },
    { 541, 291, 63, 22, "PAINT", "starts ToasterPaint. Not part of NT-Toaster." },
    { 605, 291, 47, 22, "CG", "starts ToasterCG, the character generator. Not part of NT-Toaster." },
    { 653, 291, 47, 22, "3D", "starts LightWave 3D. Not part of NT-Toaster." },
    { 540, 318, 160, 20, "VT4000 / 100", "the framestore name and number the Switcher loaded by number. NT-Toaster loads by file: LOAD, or right-click DV1 / DV2." },
    { 540, 388, 160, 22, "SUPERIMPOSE", "the overlay source for keying. Keying is not in NT-Toaster yet." },
    { 540, 410, 160, 24, "SUPERIMPOSE", "the overlay's colour and level. Keying is not in NT-Toaster yet." },
};
static const dead_t g_dead20[] = {
    { 44, 233, 60, 38, "PROJECT", "the Toaster 2.0's project and setup button. NT-Toaster's settings are in the menus and in nt-toaster.ini." },
    { 108, 233, 60, 38, "TOASTERPAINT", "starts ToasterPaint. Not part of NT-Toaster." },
    { 172, 233, 60, 38, "CHROMAFX", "starts ChromaFX, the colour-processing effects. Not part of NT-Toaster." },
    { 236, 233, 60, 38, "CG", "starts ToasterCG, the character generator. Not part of NT-Toaster." },
    { 300, 233, 60, 38, "3D", "starts LightWave 3D. Not part of NT-Toaster." },
    { 44, 273, 332, 32, "OVERLAY", "the overlay (key) bus: which source is keyed over Program. Keying is not in NT-Toaster yet." },
    { 477, 256, 206, 100, "EFFECT NAME AND FRAMESTORE", "the selected effect's name and number, the framestore load and save buttons and the key direction. The name is in the tip of each crouton." },
    { 505, 315, 24, 20, "DIRECTION", "which way the T-bar takes the picture. NT-Toaster always goes Preview to Program." },
};

/* Where everything is on each Switcher's screen (716x484 both). The live parts are drawn over the
   background picture at these places; the rest of the screen is the picture. */
typedef struct {
    int cell_x, cell_y, cell_dx, cell_dy, cell_w, cell_h;          /* the effect grid, 8 x 4 */
    int tab_x, tab_y, tab_dx, tab_w, tab_h, ntabs;                /* the page tabs */
    int bus_x, bus_dx, bus_w, bus_h, busp_y, busv_y, bkg_x;        /* the bus rows (bkg_x 0: no BKG button) */
    int take_x, take_y, take_w, take_h, auto_x, auto_y, auto_w, auto_h;
    int spd_x, spd_y, spd_dx, spd_w, spd_h;
    int tbar_x, tbar_y, tbar_w, tbar_h, tbar_travel, slot_x, slot_y, slot_h;   /* handle at rest, its travel, the slot */
    int frz_x, frz_y, frz_w, frz_h;                                /* FREEZE */
    int load_x, load_y, load_w, load_h, save_x, save_y, save_w, save_h;   /* the framestore load and save controls (save_w 0: none on the panel) */
    int tbar_lit;                                                  /* light the handle while an effect runs */
    const dead_t *dead; int ndead;
    const char *title;
} panel_desc_t;
static const panel_desc_t g_panel31 = {
    61, 44, 80, 50, 78, 50,   237, 246, 32, 32, 20, 9,   60, 48, 48, 32, 298, 360, 0,
    156, 414, 63, 22,  240, 414, 62, 22,   302, 414, 32, 32, 22,
    418, 292, 82, 24, 90,  450, 286, 120,   60, 414, 80, 22,  540, 340, 160, 22,  0, 0, 0, 0,  1,
    g_dead31, (int)(sizeof g_dead31 / sizeof g_dead31[0]), "VIDEO TOASTER 4000 3.1" };
static const panel_desc_t g_panel20 = {
    44, 29, 80, 50, 80, 50,   396, 233, 48, 46, 18, 6,   44, 48, 46, 32, 321, 369, 332,
    523, 358, 64, 30,  523, 393, 64, 30,   588, 393, 32, 30, 30,
    411, 316, 82, 20, 92,  444, 308, 120,   588, 358, 96, 30,  583, 367, 34, 40,  647, 367, 38, 40,  0,
    g_dead20, (int)(sizeof g_dead20 / sizeof g_dead20[0]), "VIDEO TOASTER 2.0" };
static const panel_desc_t *pd(void) { return g_gen ? &g_panel31 : &g_panel20; }

/* input tiles, the two monitors, the output buttons and the information strip, in window pixels */
static RECT r_in[4], r_prog, r_prevw, r_info, r_ostat;   /* r_ostat: the line under Program that names the live outputs */
static int g_winw = 1200, g_winh = 560;
#define MARGIN 12
#define GAP 12
#define INFO_H 48

/* Everything lines up with the panel: the input tiles fill its height on the left, Program and Preview on the
   right, the window is as wide as that makes it. */
static void layout(void) {
    int S = g_scale, ph = panel_hpx(), H = ph + INFO_H;
    int th = (H - 3 * GAP) / 4, tw = th * 4 / 3;
    int bh = 18, lh = 22;                                 /* the output status line under Program; the monitor titles */
    int mh = (H - GAP - 2 * lh - bh - 6) / 2, mw = mh * 4 / 3;
    int x = MARGIN;
    for (int i = 0; i < 4; i++) SetRect(&r_in[i], x, MARGIN + i * (th + GAP), x + tw, MARGIN + i * (th + GAP) + th);
    x += tw + GAP; g_px = x; g_py = MARGIN;
    SetRect(&r_info, g_px, g_py + ph, g_px + PANEL_W * S, g_py + H);
    x += PANEL_W * S + GAP;
    SetRect(&r_prog, x, MARGIN + lh, x + mw, MARGIN + lh + mh);
    SetRect(&r_ostat, x, r_prog.bottom + 6, x + mw, r_prog.bottom + 6 + bh);
    int py = r_prog.bottom + 6 + bh + GAP + lh;
    SetRect(&r_prevw, x, py, x + mw, py + mh);
    g_winw = x + mw + MARGIN; g_winh = MARGIN + H + MARGIN;
}
static int pages(void) { int n = (g_ncells + 31) / 32; return n < 1 ? 1 : n > 9 ? 9 : n; }

static double transition_pos(void) {
    if (g_fxpos >= 0 && g_run) { int n = tc_fx_fields(g_run) - g_run_first; return g_hold.period ? (double)(g_fxpos - g_run_first) / (double)(g_hold.end > g_run_first ? g_hold.end - g_run_first : 1) * 0.5 : (double)(g_fxpos - g_run_first) / (double)(n > 0 ? n : 1); }
    return g_tbar;
}

/* Compose the panel. */
static void compose_panel(void) {
    char s[200], nm[24];
    const panel_desc_t *P = pd();
    g_nhits = 0;
    GdiFlush();
    const piece_t *back = piece("panel");
    if (back && back->w == PANEL_W && back->h == PANEL_H) p_blit(back, 0, 0, BL_OPAQUE);
    else {                                                /* no picture of the Switcher's screen: draw the frame of it */
        for (int i = 0; i < PANEL_W * PANEL_H; i++) g_pbits[i] = g_bg;
        for (int k = 0; k < P->ndead; k++) { const dead_t *d = &P->dead[k]; p_button(d->x, d->y, d->w, d->h, 0); if (d->w < 100) p_text_centred(d->x, d->y + (d->h - 12) / 2, d->w, d->name); }
        p_text_centred(60, 450, 596, P->title);
    }
    /* effects grid */
    for (int k = 0; k < 32; k++) {
        int idx = g_page * 32 + k; int x = P->cell_x + P->cell_dx * (k % 8), y = P->cell_y + P->cell_dy * (k / 8);
        if (idx >= g_ncells) { p_fill(x, y, P->cell_w, P->cell_h, g_bg); continue; }
        const cell_t *c = &g_cells[idx];
        _snprintf(s, sizeof s, "cell_%s", c->cell); const piece_t *p = piece(s);
        if (p) p_blit(p, x, y, idx == g_sel ? BL_LIT : c->has_script ? BL_OPAQUE : BL_DIM);
        else {                                            /* no native picture: the grid file's icon in a drawn frame */
            p_button(x, y, P->cell_w, P->cell_h, idx == g_sel);
            if (c->has_icon) for (int j = 0; j < 40; j++) for (int i = 0; i < 70; i++) {
                const unsigned char *q = c->icon + ((size_t)(j * 48 / 40) * 80 + (i * 80 / 70)) * 3;
                uint32_t col = 0xFF000000u | ((uint32_t)q[2] << 16) | ((uint32_t)q[1] << 8) | q[0];
                g_pbits[(y + 5 + j) * PANEL_W + x + 4 + i] = c->has_script ? col : dim_colour(col);
            }
        }
        hit_add(x, y, P->cell_w, P->cell_h, H_CELL, k);
    }
    /* the inactive originals */
    for (int k = 0; k < P->ndead; k++) hit_add(P->dead[k].x, P->dead[k].y, P->dead[k].w, P->dead[k].h, H_DEAD, k);
    { int lit = g_frozen && g_main == BUS_DV1; const piece_t *f = piece(lit ? "freeze_lit" : "freeze");
      if (f) p_blit(f, P->frz_x, P->frz_y, BL_OPAQUE); else if (lit) p_relight(P->frz_x, P->frz_y, P->frz_w, P->frz_h);
      hit_add(P->frz_x, P->frz_y, P->frz_w, P->frz_h, H_FREEZE, 0);
      hit_add(P->load_x, P->load_y, P->load_w, P->load_h, H_FSLOAD, 0);
      if (P->save_w) hit_add(P->save_x, P->save_y, P->save_w, P->save_h, H_FSSAVE, 0); }
    /* tabs */
    for (int k = 0; k < P->ntabs; k++) {
        int x = P->tab_x + P->tab_dx * k; _snprintf(nm, sizeof nm, "tab_%c", 'A' + k); const piece_t *t = piece(nm);
        _snprintf(nm, sizeof nm, "tab_%c_lit", 'A' + k); const piece_t *tl = piece(nm);
        if (t && k == g_page && tl) p_blit(tl, x, P->tab_y, BL_OPAQUE);
        else if (t) p_blit(t, x, P->tab_y, k == g_page ? BL_LIT : k < pages() ? BL_OPAQUE : BL_DIM);
        else { p_button(x, P->tab_y, P->tab_w, P->tab_h, k == g_page); char b[2] = { (char)('A' + k), 0 }; p_text_centred(x, P->tab_y + 4, P->tab_w, b); }
        if (k < pages()) hit_add(x, P->tab_y, P->tab_w, P->tab_h, H_TAB, k);
    }
    /* the bus rows */
    for (int row = 0; row < 2; row++) {
        int y = row ? P->busv_y : P->busp_y, cur = row ? g_prev : g_main;
        for (int k = 0; k < 7; k++) {
            int src = k < 4 ? k + 1 : k == 4 ? BUS_DV1 : k == 5 ? BUS_DV2 : BUS_BKG, x = k < 6 ? P->bus_x + P->bus_dx * k : P->bkg_x, lit = cur == src;
            if (k == 6 && !P->bkg_x) break;
            if (k < 4) _snprintf(nm, sizeof nm, lit ? "bus_%d_lit" : "bus_%d", k + 1);
            else _snprintf(nm, sizeof nm, lit ? "bus_%s_lit" : "bus_%s", k == 4 ? "DV1" : k == 5 ? "DV2" : "BKG");
            const piece_t *b = piece(nm);
            if (b) p_blit(b, x, y, BL_OPAQUE);
            else if (k == 4 || k == 5) { if (lit) p_relight(x, y, P->bus_w, P->bus_h); }   /* the background shows it unlit; light it in place */
            else {                                        /* older skin: a blank face and the digit as ink */
                b = piece(lit ? "btn48_lit" : "btn48"); if (b) p_blit(b, x, y, BL_OPAQUE); else p_button(x, y, P->bus_w, P->bus_h, lit);
                if (k < 4) { _snprintf(nm, sizeof nm, "f_b_%d", k + 1); const piece_t *d = piece(nm); if (d) p_blit(d, x + (P->bus_w - d->w) / 2, y + (P->bus_h - d->h) / 2, BL_INK); }
                else p_text_centred(x, y + (P->bus_h - 12) / 2, P->bus_w, "BKG");
            }
            hit_add(x, y, P->bus_w, P->bus_h, row ? H_BUSV : H_BUSP, src);
        }
    }
    /* take, auto, speeds */
    { const piece_t *t = piece("take"); if (t) p_blit(t, P->take_x, P->take_y, BL_OPAQUE); else { p_button(P->take_x, P->take_y, P->take_w, P->take_h, 0); p_text_centred(P->take_x, P->take_y + 5, P->take_w, "TAKE"); } hit_add(P->take_x, P->take_y, P->take_w, P->take_h, H_TAKE, 0); }
    { const piece_t *a = piece(g_fxpos >= 0 ? "auto_lit" : "auto"); if (a) p_blit(a, P->auto_x, P->auto_y, BL_OPAQUE); else { p_button(P->auto_x, P->auto_y, P->auto_w, P->auto_h, g_fxpos >= 0); p_text_centred(P->auto_x, P->auto_y + 5, P->auto_w, "AUTO"); } hit_add(P->auto_x, P->auto_y, P->auto_w, P->auto_h, H_AUTO, 0); }
    for (int k = 0; k < 3; k++) {
        int x = P->spd_x + P->spd_dx * k, lit = g_speed == "SMF"[k];
        _snprintf(nm, sizeof nm, lit ? "spd_%c_lit" : "spd_%c", "SMF"[k]); const piece_t *b = piece(nm);
        if (b) p_blit(b, x, P->spd_y, BL_OPAQUE);
        else {
            b = piece(lit ? "spd_lit" : "spd"); if (b) p_blit(b, x, P->spd_y, BL_OPAQUE); else p_button(x, P->spd_y, P->spd_w, P->spd_h, lit);
            char ch[2] = { "SMF"[k], 0 }; p_text_centred(x, P->spd_y + 5, P->spd_w, ch);
        }
        hit_add(x, P->spd_y, P->spd_w, P->spd_h, H_SPD, k);
    }
    /* the T-bar: the slot runs the whole way, the handle rides over it */
    { const piece_t *slot = piece("tbar_slot"), *hd = piece("tbar_handle");
      double pos = transition_pos(); int hy = P->tbar_y + (int)(pos * P->tbar_travel);
      int top = P->slot_y < P->tbar_y ? P->slot_y : P->tbar_y, bottom = P->slot_y + P->slot_h > P->tbar_y + P->tbar_travel + P->tbar_h ? P->slot_y + P->slot_h : P->tbar_y + P->tbar_travel + P->tbar_h;
      p_fill(P->tbar_x, top, P->tbar_w, bottom - top, g_bg);
      if (slot) p_blit(slot, P->slot_x, P->slot_y, BL_OPAQUE); else p_fill(P->slot_x + 5, P->slot_y, 6, P->slot_h, C_DARK);
      if (hd) p_blit(hd, P->tbar_x, hy, (P->tbar_lit && (g_dragging || g_tcur >= 0 || g_fxpos >= 0)) ? BL_LITFACE : BL_OPAQUE); else p_button(P->tbar_x, hy, P->tbar_w, P->tbar_h, g_dragging);
      hit_add(P->tbar_x, top, P->tbar_w, bottom - top, H_TBAR, 0); }
}

static void blit_pic(HDC dc, const RECT *r, const tc_rgba *bgra) {
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = PW; bi.bmiHeader.biHeight = -PH;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, NULL);
    StretchDIBits(dc, r->left, r->top, r->right - r->left, r->bottom - r->top, 0, 0, PW, PH, bgra, &bi, DIB_RGB_COLORS, SRCCOPY);
}
static void fill(HDC dc, const RECT *r, COLORREF c) { HBRUSH b = CreateSolidBrush(c); FillRect(dc, r, b); DeleteObject(b); }
static void frame(HDC dc, const RECT *r, COLORREF c, int w) {
    HPEN p = CreatePen(PS_SOLID, w, c); HGDIOBJ op = SelectObject(dc, p), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, r->left, r->top, r->right, r->bottom); SelectObject(dc, op); SelectObject(dc, ob); DeleteObject(p);
}
static void label(HDC dc, const RECT *r, const char *s, COLORREF c, HFONT f, UINT fmt) {
    HGDIOBJ of = SelectObject(dc, f); SetTextColor(dc, c); SetBkMode(dc, TRANSPARENT);
    RECT rr = *r; DrawTextA(dc, s, -1, &rr, fmt); SelectObject(dc, of);
}
/* a bevelled box around a picture, in the panel's colours but at window scale */
static void monitor_frame(HDC dc, const RECT *r, COLORREF edge) {
    RECT o = { r->left - 6, r->top - 6, r->right + 6, r->bottom + 6 }; fill(dc, &o, RGB(48, 48, 48));
    RECT i2 = { r->left - 4, r->top - 4, r->right + 4, r->bottom + 4 }; fill(dc, &i2, RGB(144, 146, 144));
    RECT i3 = { r->left - 2, r->top - 2, r->right + 2, r->bottom + 2 }; fill(dc, &i3, edge);
}
/* a Toaster-style button at window scale (the output buttons under the Program monitor) */
static const char *source_label(const input_t *in, char *buf, int cap) {
    const char *s = in->src;
    switch (source_kind(s)) {
    case SRC_NONE: return "right-click or drop a source here";
    case SRC_DSHOW: _snprintf(buf, cap, "camera: %s", s + 6); return buf;
    case SRC_DESKTOP: return !_strnicmp(s, "window:", 7) ? s : "desktop";
    case SRC_NDI: _snprintf(buf, cap, "NDI: %s", s + 4); return buf;
    case SRC_URL: return s;
    default: { const char *nm = strrchr(s, '\\'); return nm ? nm + 1 : s; }
    }
}

/* the float-over tip: what is under the pointer, after a short rest */
static char g_tip[320]; static POINT g_tip_pt; static DWORD g_tip_t; static int g_tip_on;


static void paint(HWND hwnd, HDC wdc) {
    RECT cr; GetClientRect(hwnd, &cr);
    HDC dc = CreateCompatibleDC(wdc); HBITMAP bmp = CreateCompatibleBitmap(wdc, cr.right, cr.bottom); HGDIOBJ obmp = SelectObject(dc, bmp);
    fill(dc, &cr, RGB(98, 96, 96));
    char s[400], lb[300];
    for (int i = 0; i < 4; i++) {
        monitor_frame(dc, &r_in[i], (g_main == i + 1) ? RGB(242, 224, 112) : (g_prev == i + 1) ? RGB(120, 220, 120) : RGB(98, 96, 96));
        if (g_in[i].src[0]) blit_pic(dc, &r_in[i], g_show_in[i]); else fill(dc, &r_in[i], RGB(20, 20, 20));
        RECT t = { r_in[i].left + 5, r_in[i].top + 3, r_in[i].right - 4, r_in[i].top + 21 };
        _snprintf(s, sizeof s, "%d  %.34s%s%s", i + 1, source_label(&g_in[i], lb, sizeof lb), g_in[i].note[0] ? "  " : "", g_in[i].note);
        label(dc, &t, s, RGB(255, 255, 160), g_small, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    /* the panel: at the TV aspect through the row resampler, then enlarged by a whole number without filtering */
    compose_panel();
    { HDC src = g_pdc; int sh = PANEL_H;
      if (g_tv) { resample_tv(); src = g_tvdc; sh = TV_H; }
      if (g_scale == 1) BitBlt(dc, g_px, g_py, PANEL_W, sh, src, 0, 0, SRCCOPY);
      else { SetStretchBltMode(dc, COLORONCOLOR); StretchBlt(dc, g_px, g_py, PANEL_W * g_scale, sh * g_scale, src, 0, 0, PANEL_W, sh, SRCCOPY); } }
    /* the information strip under it: status, the transition bar, the card */
    { RECT t = { r_info.left + 4, r_info.top + 6, r_info.right - 4, r_info.top + 26 };
      label(dc, &t, g_status, RGB(240, 240, 230), g_font, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
      int have = 0; for (int k = 0; k < g_ncells; k++) have += g_cells[k].has_script;
      _snprintf(s, sizeof s, "%s   %d of %d effects", g_gen ? "Toaster 4000 card, Toaster 3.1 effects" : "Original card, Toaster 2.0 effects", have, g_ncells);
      RECT c = { r_info.left + 4, r_info.top + 28, r_info.right - 4, r_info.bottom }; label(dc, &c, s, RGB(190, 190, 184), g_small, DT_RIGHT | DT_SINGLELINE);
      if (g_fxpos >= 0 && g_run) { double pos = transition_pos(); int w = (r_info.right - r_info.left) / 2;
          RECT bar = { r_info.left + 4, r_info.top + 32, r_info.left + 4 + w, r_info.top + 40 }; fill(dc, &bar, RGB(48, 48, 48));
          RECT in = { bar.left + 1, bar.top + 1, bar.left + 1 + (int)((w - 2) * pos), bar.bottom - 1 }; fill(dc, &in, g_holding ? RGB(210, 210, 208) : RGB(242, 224, 112)); } }
    /* monitors and the output buttons */
    RECT t1 = { r_prog.left, r_prog.top - 22, r_prog.right, r_prog.top - 4 }; label(dc, &t1, "PROGRAM", RGB(242, 224, 112), g_font, DT_LEFT | DT_SINGLELINE);
    RECT t2 = { r_prevw.left, r_prevw.top - 22, r_prevw.right, r_prevw.top - 4 }; label(dc, &t2, "PREVIEW", RGB(120, 220, 120), g_font, DT_LEFT | DT_SINGLELINE);
    monitor_frame(dc, &r_prog, RGB(20, 20, 20)); blit_pic(dc, &r_prog, g_show_prog);
    monitor_frame(dc, &r_prevw, RGB(20, 20, 20)); blit_pic(dc, &r_prevw, g_show_prev);
    /* the line under Program: what is live on it (right-click the monitor for the choices), and the sound level */
    { char *q = s; *q = 0; int live = 0;
      if (g_outwnd && IsWindowVisible(g_outwnd)) { q += _snprintf(q, 40, "WINDOW   "); live++; }
      if (g_rec.on) { q += _snprintf(q, 40, "REC %u:%02u   ", g_rec.frames / 30 / 60, g_rec.frames / 30 % 60); live++; }
      if (g_stream.on) { q += _snprintf(q, 40, "STREAM %u:%02u   ", g_stream.frames / 30 / 60, g_stream.frames / 30 % 60); live++; }
      if (g_ndi_out) { q += _snprintf(q, 40, "NDI   "); live++; }
      if (!g_sound) { q += _snprintf(q, 40, "MUTED"); live++; }
      else if (g_hold_sound) q += _snprintf(q, 40, "SOUND HELD");
      RECT t = { r_ostat.left + 2, r_ostat.top, r_ostat.right - 70, r_ostat.bottom };
      label(dc, &t, s[0] ? s : "right-click for outputs", live ? RGB(255, 255, 160) : RGB(150, 150, 146), g_small, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
      RECT m0 = { r_ostat.right - 64, r_ostat.top + 5, r_ostat.right, r_ostat.top + 11 }; fill(dc, &m0, RGB(48, 48, 48));
      if (g_sound) { RECT m = { m0.left + 1, m0.top + 1, m0.left + 1 + (int)(62 * (g_peak > 1 ? 1 : g_peak)), m0.bottom - 1 }; fill(dc, &m, RGB(40, 200, 60)); } }
    /* the tip */
    if (g_tip_on && g_tip[0] && GetTickCount() - g_tip_t > 350) {
        RECT m = { 0, 0, 420, 0 }; HGDIOBJ of = SelectObject(dc, g_small); DrawTextA(dc, g_tip, -1, &m, DT_CALCRECT | DT_WORDBREAK); SelectObject(dc, of);
        int w = m.right + 14, h = m.bottom + 8, x = g_tip_pt.x + 14, y = g_tip_pt.y + 20;
        if (x + w > cr.right - 2) x = cr.right - 2 - w; if (y + h > cr.bottom - 2) y = g_tip_pt.y - h - 4; if (x < 2) x = 2; if (y < 2) y = 2;
        RECT box = { x, y, x + w, y + h }; fill(dc, &box, RGB(48, 48, 48));
        RECT in = { x + 1, y + 1, x + w - 1, y + h - 1 }; fill(dc, &in, RGB(250, 246, 200));
        RECT tx = { x + 7, y + 4, x + w - 7, y + h - 4 }; label(dc, &tx, g_tip, RGB(10, 10, 10), g_small, DT_LEFT | DT_WORDBREAK);
    }
    BitBlt(wdc, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obmp); DeleteObject(bmp); DeleteDC(dc);
}

/* Save the window's own rendering to a BMP file (no screen capture involved). */
static void snapshot(HWND hwnd, const char *path) {
    RECT cr; GetClientRect(hwnd, &cr);
    BITMAPINFO bi; memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = cr.right; bi.bmiHeader.biHeight = -cr.bottom;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HDC wdc = GetDC(hwnd); HDC dc = CreateCompatibleDC(wdc);
    HBITMAP dib = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (dib && bits) {
        HGDIOBJ old = SelectObject(dc, dib);
        paint(hwnd, dc); GdiFlush();
        FILE *f = fopen(path, "wb");
        if (f) {
            DWORD size = (DWORD)cr.right * (DWORD)cr.bottom * 4;
            BITMAPFILEHEADER fh; memset(&fh, 0, sizeof fh);
            fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof bi.bmiHeader; fh.bfSize = fh.bfOffBits + size;
            fwrite(&fh, sizeof fh, 1, f); fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f); fwrite(bits, 1, size, f); fclose(f);
        }
        SelectObject(dc, old);
    }
    if (dib) DeleteObject(dib);
    DeleteDC(dc); ReleaseDC(hwnd, wdc);
}

static int hit(const RECT *r, int x, int y) { POINT p = { x, y }; return PtInRect(r, p); }
static const hit_t *panel_hit(int wx, int wy) {
    int x = (wx - g_px) / g_scale, y = (int)((wy - g_py) * (double)PANEL_H / panel_hpx());
    if (wx < g_px || wy < g_py) return NULL;
    for (int k = g_nhits - 1; k >= 0; k--) if (hit(&g_hits[k].r, x, y)) return &g_hits[k];   /* the last added wins: live controls over inactive areas */
    return NULL;
}
static void tbar_from_mouse(int wy) {
    double y = (wy - g_py) * (double)PANEL_H / panel_hpx();
    double t = (y - (pd()->tbar_y + pd()->tbar_h / 2)) / (double)pd()->tbar_travel;
    g_tbar = t < 0 ? 0 : t > 1 ? 1 : t;
}

/* what the tip says for the thing under the pointer; empty for nothing */
static void tip_for(int x, int y, char *s, int cap) {
    s[0] = 0; char lb[300];
    for (int i = 0; i < 4; i++) if (hit(&r_in[i], x, y)) { _snprintf(s, cap, "Input %d: %s\nClick: on Preview.  Right-click: choose a source.  Or drop a file here.", i + 1, source_label(&g_in[i], lb, sizeof lb)); return; }
    if (hit(&r_prog, x, y) || hit(&r_ostat, x, y)) { strncpy(s, "Program, the card's output. Right-click: its own window (O), record (F9), stream (F10), NDI, sound (A).", cap - 1); s[cap - 1] = 0; return; }
    if (hit(&r_prevw, x, y)) { strncpy(s, "Preview, the card's other output. Right-click: its own window (Shift+O).", cap - 1); s[cap - 1] = 0; return; }
    const hit_t *h = panel_hit(x, y);
    if (!h) return;
    switch (h->kind) {
    case H_CELL: {
        int idx = g_page * 32 + h->arg; if (idx >= g_ncells) break;
        const cell_t *c = &g_cells[idx]; char have[8] = "", path[MAX_PATH]; int n = 0;
        for (int k = 0; k < 3; k++) if (find_script(c->cell, "SMF"[k], path)) { have[n++] = "SMF"[k]; have[n++] = ' '; }
        if (n) have[n - 1] = 0;
        _snprintf(s, cap, "%s   %s\n%s", c->cell, c->label, n ? (n > 1 ? "recorded at " : "recorded at ") : "no recording yet");
        if (n) strncat(s, have, cap - strlen(s) - 1);
        break; }
    case H_TAB: _snprintf(s, cap, "Effects page %c (PgUp / PgDn)", 'A' + h->arg); break;
    case H_BUSP: if (h->arg == BUS_BKG) strncpy(s, "BKG: the background matte on Program (key B)", cap - 1);
                 else if (h->arg >= BUS_DV1) _snprintf(s, cap, "DV%d, framestore bank %d, on Program (key %d)%s%s.  Right-click: load a framestore file into it, or save it as one.", h->arg - 4, h->arg - 4, h->arg, g_fsname[h->arg - BUS_DV1][0] ? ". It holds " : "", g_fsname[h->arg - BUS_DV1]);
                 else _snprintf(s, cap, "Input %d on Program (key %d).  B: the background matte.", h->arg, h->arg); break;
    case H_BUSV: if (h->arg == BUS_BKG) strncpy(s, "BKG: the background matte on Preview (key N)", cap - 1);
                 else if (h->arg >= BUS_DV1) _snprintf(s, cap, "DV%d, framestore bank %d, on Preview (key %c)%s%s.  Right-click: load a framestore file into it, or save it as one.", h->arg - 4, h->arg - 4, "TY"[h->arg - BUS_DV1], g_fsname[h->arg - BUS_DV1][0] ? ". It holds " : "", g_fsname[h->arg - BUS_DV1]);
                 else _snprintf(s, cap, "Input %d on Preview (key %c).  N: the background matte.", h->arg, "QWER"[h->arg - 1]); break;
    case H_FREEZE: strncpy(s, g_frozen && g_main == BUS_DV1 ? "FREEZE is on: Program shows the frozen picture in DV1. Click to put the old source back." : "FREEZE: grab the Program picture into DV1 and show it (key Z).", cap - 1); break;
    case H_FSLOAD: strncpy(s, "Load a Toaster framestore file (1.0 or 2.0 / 4000 form) into DV1. Right-click DV2 to load into DV2.", cap - 1); break;
    case H_FSSAVE: strncpy(s, "Save DV1 as a Toaster framestore file, in the 2.0 / 4000 or the 1.0 form.", cap - 1); break;
    case H_TAKE: strncpy(s, "TAKE: cut Preview to Program (Enter)", cap - 1); break;
    case H_AUTO: strncpy(s, "AUTO: run the selected effect (Space). On a holding effect, AUTO again takes it off.", cap - 1); break;
    case H_SPD: _snprintf(s, cap, "%s (key %c)", h->arg == 0 ? "Slow" : h->arg == 1 ? "Medium" : "Fast", "SMF"[h->arg]); break;
    case H_TBAR: strncpy(s, "T-bar: drag to run the effect by hand. Let go at the bottom to finish, at the top to cancel.", cap - 1); break;
    case H_DEAD: _snprintf(s, cap, "%s: %s", pd()->dead[h->arg].name, pd()->dead[h->arg].what); break;
    }
    s[cap - 1] = 0;
}
static void track_tip(HWND hwnd, int x, int y) {
    char t[320]; tip_for(x, y, t, sizeof t);
    if (strcmp(t, g_tip)) { strcpy(g_tip, t); g_tip_t = GetTickCount(); g_tip_pt.x = x; g_tip_pt.y = y; }
    TRACKMOUSEEVENT tm; tm.cbSize = sizeof tm; tm.dwFlags = TME_LEAVE; tm.hwndTrack = hwnd; tm.dwHoverTime = 0; TrackMouseEvent(&tm);
}

/* ---- the menu bar: the controls the Toaster's panel never had */
enum { M_REC = 1001, M_STREAM, M_STREAM_SET, M_OUTWIN, M_PREVWIN, M_NDI, M_SOUND, M_HOLDSND, M_QUIT, M_CARD20, M_CARD40, M_BKGP, M_BKGV, M_TAKE, M_AUTO, M_FREEZE, M_FSLOAD1, M_FSLOAD2, M_FSSAVE1, M_FSSAVE2, M_SCALE1, M_SCALE2, M_TIPS, M_TV, M_SQUARE, M_ABOUT };
static HMENU g_menu; static int g_tips = 1;
static void set_scale(HWND hwnd, int sc);
static int scale_fits(int sc) {
    RECT wa; SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
    int save = g_scale; g_scale = sc; layout(); int w = g_winw, h = g_winh; g_scale = save; layout();
    RECT wr = { 0, 0, w, h }; AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX, TRUE);
    return wr.right - wr.left <= wa.right - wa.left && wr.bottom - wr.top <= wa.bottom - wa.top;
}
static HMENU build_menu(void) {
    HMENU bar = CreateMenu(), out = CreatePopupMenu(), sw = CreatePopupMenu(), card = CreatePopupMenu(), view = CreatePopupMenu(), help = CreatePopupMenu();
    AppendMenuA(out, MF_STRING, M_OUTWIN, "Program &window\tO");
    AppendMenuA(out, MF_STRING, M_PREVWIN, "Pre&view window\tShift+O");
    AppendMenuA(out, MF_STRING, M_REC, "&Record Program\tF9");
    AppendMenuA(out, MF_STRING, M_STREAM, "&Stream Program\tF10");
    AppendMenuA(out, MF_STRING, M_STREAM_SET, "Stream &address...");
    AppendMenuA(out, MF_STRING, M_NDI, "&NDI output");
    AppendMenuA(out, MF_STRING, M_SOUND, "S&ound\tA");
    AppendMenuA(out, MF_STRING, M_HOLDSND, "&Hold sound on the old source until a transition ends");
    AppendMenuA(out, MF_SEPARATOR, 0, NULL);
    AppendMenuA(out, MF_STRING, M_QUIT, "&Quit\tEsc");
    AppendMenuA(sw, MF_STRING, M_TAKE, "&Take\tEnter");
    AppendMenuA(sw, MF_STRING, M_AUTO, "&Auto\tSpace");
    AppendMenuA(sw, MF_SEPARATOR, 0, NULL);
    AppendMenuA(sw, MF_STRING, M_BKGP, "Background matte on &Program\tB");
    AppendMenuA(sw, MF_STRING, M_BKGV, "Background matte on Pre&view\tN");
    AppendMenuA(sw, MF_SEPARATOR, 0, NULL);
    AppendMenuA(sw, MF_STRING, M_FREEZE, "&Freeze Program into DV1\tZ");
    AppendMenuA(sw, MF_STRING, M_FSLOAD1, "Load a framestore file into DV&1...");
    AppendMenuA(sw, MF_STRING, M_FSLOAD2, "Load a framestore file into DV&2...");
    AppendMenuA(sw, MF_STRING, M_FSSAVE1, "Save DV1 as a framestore file...");
    AppendMenuA(sw, MF_STRING, M_FSSAVE2, "Save DV2 as a framestore file...");
    AppendMenuA(card, MF_STRING, M_CARD20, "&Original Toaster card, Toaster 2.0 effects\tC");
    AppendMenuA(card, MF_STRING, M_CARD40, "Toaster &4000 card, Toaster 3.1 effects\tC");
    AppendMenuA(view, MF_STRING, M_SCALE1, "Panel at &1x");
    AppendMenuA(view, MF_STRING, M_SCALE2, "Panel at &2x");
    AppendMenuA(view, MF_SEPARATOR, 0, NULL);
    AppendMenuA(view, MF_STRING, M_TV, "&TV aspect (4:3, as on the Toaster's monitor)");
    AppendMenuA(view, MF_STRING, M_SQUARE, "&Square pixels (716 x 484, as the Toaster held them)");
    AppendMenuA(view, MF_SEPARATOR, 0, NULL);
    AppendMenuA(view, MF_STRING, M_TIPS, "&Tips under the pointer");
    AppendMenuA(help, MF_STRING, M_ABOUT, "&About NT-Toaster, keys and credits\tF1");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)out, "&Output");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)sw, "&Switcher");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)card, "&Card");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)view, "&View");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)help, "&Help");
    return bar;
}
static void menu_sync(void) {
    if (!g_menu) return;
    CheckMenuItem(g_menu, M_REC, g_rec.on ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, M_STREAM, g_stream.on ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, M_OUTWIN, (g_outwnd && IsWindowVisible(g_outwnd)) ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, M_PREVWIN, (g_prevwnd && IsWindowVisible(g_prevwnd)) ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, M_HOLDSND, g_hold_sound ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, M_FREEZE, (g_frozen && g_main == BUS_DV1) ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, M_NDI, g_ndi_out ? MF_CHECKED : MF_UNCHECKED);
    EnableMenuItem(g_menu, M_NDI, ndi_available() ? MF_ENABLED : MF_GRAYED);
    CheckMenuItem(g_menu, M_SOUND, g_sound ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuRadioItem(g_menu, M_CARD20, M_CARD40, g_gen ? M_CARD40 : M_CARD20, MF_BYCOMMAND);
    CheckMenuRadioItem(g_menu, M_SCALE1, M_SCALE2, g_scale == 2 ? M_SCALE2 : M_SCALE1, MF_BYCOMMAND);
    EnableMenuItem(g_menu, M_SCALE2, scale_fits(2) ? MF_ENABLED : MF_GRAYED);
    CheckMenuItem(g_menu, M_TIPS, g_tips ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuRadioItem(g_menu, M_TV, M_SQUARE, g_tv ? M_TV : M_SQUARE, MF_BYCOMMAND);
}

/* ---- a small text prompt (modal) */
static struct { HWND wnd, edit; int done, ok; char *buf; int cap; } g_prompt;
static LRESULT CALLBACK promptproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wp) == 1) { GetWindowTextA(g_prompt.edit, g_prompt.buf, g_prompt.cap); g_prompt.ok = 1; g_prompt.done = 1; }
        if (LOWORD(wp) == 2) g_prompt.done = 1;
        return 0;
    case WM_CLOSE: g_prompt.done = 1; return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}
static int prompt_text(HWND owner, const char *title, const char *hint, char *buf, int cap) {
    static int registered = 0;
    if (!registered) { WNDCLASSA wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = promptproc; wc.lpszClassName = "NTPrompt"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); RegisterClassA(&wc); registered = 1; }
    RECT or; GetWindowRect(owner, &or);
    g_prompt.buf = buf; g_prompt.cap = cap; g_prompt.done = g_prompt.ok = 0;
    g_prompt.wnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "NTPrompt", title, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, or.left + 300, or.top + 300, 640, 150, owner, NULL, NULL, NULL);
    CreateWindowA("STATIC", hint, WS_CHILD | WS_VISIBLE, 12, 12, 600, 20, g_prompt.wnd, NULL, NULL, NULL);
    g_prompt.edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", buf, WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 12, 38, 600, 26, g_prompt.wnd, NULL, NULL, NULL);
    CreateWindowA("BUTTON", "OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 420, 76, 90, 28, g_prompt.wnd, (HMENU)1, NULL, NULL);
    CreateWindowA("BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 522, 76, 90, 28, g_prompt.wnd, (HMENU)2, NULL, NULL);
    HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    for (HWND c = GetWindow(g_prompt.wnd, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) SendMessageA(c, WM_SETFONT, (WPARAM)f, TRUE);
    SetFocus(g_prompt.edit); SendMessageA(g_prompt.edit, EM_SETSEL, 0, -1);
    EnableWindow(owner, FALSE);
    MSG msg;
    while (!g_prompt.done && GetMessageA(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && (msg.hwnd == g_prompt.edit || msg.hwnd == g_prompt.wnd)) { SendMessageA(g_prompt.wnd, WM_COMMAND, 1, 0); continue; }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { g_prompt.done = 1; continue; }
        if (!IsDialogMessageA(g_prompt.wnd, &msg)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
    }
    EnableWindow(owner, TRUE); SetForegroundWindow(owner);
    DestroyWindow(g_prompt.wnd); g_prompt.wnd = NULL;
    return g_prompt.ok;
}

static void toggle_record(void) {
    if (g_rec.on) { sink_stop(&g_rec); status("Recorded %s", g_rec.target); }
    else if (rec_start()) status("Recording Program to %s", g_rec.target);
    else status("Could not start the recording (ffmpeg: %s)", g_ffmpeg);
}

static int ask_stream_url(HWND hwnd) {
    if (!prompt_text(hwnd, "Stream destination", "RTMP, SRT, UDP or RTSP address, e.g. rtmp://a.rtmp.youtube.com/live2/KEY or srt://host:9000", g_stream_url, sizeof g_stream_url)) return 0;
    ini_set("stream_url", g_stream_url);
    return g_stream_url[0] != 0;
}
static void toggle_stream(HWND hwnd) {
    if (g_stream.on) { sink_stop(&g_stream); status("Stream to %s ended", g_stream.target); return; }
    if (!g_stream_url[0] || (GetKeyState(VK_SHIFT) & 0x8000)) {
        if (!prompt_text(hwnd, "Stream destination", "RTMP, SRT, UDP or RTSP address, e.g. rtmp://a.rtmp.youtube.com/live2/KEY or srt://host:9000  (Shift-click STREAM to change it later)", g_stream_url, sizeof g_stream_url)) return;
        ini_set("stream_url", g_stream_url);
        if (!g_stream_url[0]) return;
    }
    if (stream_start()) status("Streaming Program to %s", g_stream.target);
    else status("Could not start the stream to %s", g_stream_url);
}

/* ---- the About window: what this is, who made what, and the keys */
static HWND g_about;
static const char *ABOUT_TEXT =
    "NT-Toaster  (alpha, November 2026)\n"
    "A software Video Toaster: the 1990 NewTek card and the Toaster 4000 card as a C model, driven by the "
    "effects of the real Switcher software, running on today's video sources.\n\n"
    "How it works\n"
    "Every effect here is a recording of what the real Switcher sent to the card, captured field by field "
    "from the Switcher running in the Copperline Amiga emulator, and replayed through libtoastercard, a C "
    "model of the card that matches the emulator frame for frame. The panel is the Switcher's "
    "own screen, pixel for pixel, with the live parts drawn over it.\n\n"
    "Credits\n"
    "The Video Toaster, its Switcher and its effects: NewTek, 1990-1995 (Tim Jenison, Brad Carvey, Allen "
    "Hastings, Stuart Ferguson, Kiki Stockhammer and the rest of the Topeka crew).  Switcher source "
    "released as open source by NewTek.  Copperline Amiga emulator and its Toaster card emulation: the "
    "Video-toaster-flyer project.  ffmpeg for decoding, recording and streaming.  NDI by NewTek / Vizrt.  "
    "NT-Toaster, libtoastercard and the capture tools: John Foust with Claude, 2026.\n\n"
    "Keys\n"
    "1-4  Program bus        Q W E R  Preview bus        B / N  background on Program / Preview\n"
    "Enter  TAKE        Space  AUTO (again: take a holding effect off)        S M F  speed\n"
    "PgUp / PgDn  grid page        A  sound        C  card        O  Program window (F11 there: full screen)\n"
    "F9  record        F10  stream        F1  this window        Esc  quit\n\n"
    "The panel is the Switcher's own screen. DV1 and DV2 are the card's two framestore banks: FREEZE (Z) grabs Program "
    "into DV1; right-click DV1 or DV2 (or use the Switcher menu) to load a Toaster framestore file into it, 1.0 or 2.0 / 4000 "
    "form, or to save it as one. The buttons NT-Toaster cannot do yet (SETUP, DV3, GRAPHICS, SUPERIMPOSE) say what they are. What the Toaster never had is in the menus "
    "and behind a right-click on the Program monitor: its own window, RECORD, STREAM, NDI and SOUND; a right-click on "
    "Preview gives it a window too. The line under Program names what is live. The card is in the Card menu.\n\n"
    "Inputs: drop a video, picture or folder on a tile, or right-click it for a camera, a network stream, "
    "the desktop or an NDI source.  Click a tile to put it on Preview.  Settings persist in nt-toaster.ini.\n\n"
    "Click to close.";
static LRESULT CALLBACK aboutproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    (void)lp;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps); RECT cr; GetClientRect(hwnd, &cr);
        fill(dc, &cr, RGB(98, 96, 96));
        RECT box = { 10, 10, cr.right - 10, cr.bottom - 10 }; fill(dc, &box, RGB(144, 146, 144));
        RECT hi = { 10, 10, cr.right - 10, 12 }; fill(dc, &hi, RGB(210, 210, 208)); RECT hv = { 10, 10, 12, cr.bottom - 10 }; fill(dc, &hv, RGB(210, 210, 208));
        RECT lo = { 10, cr.bottom - 12, cr.right - 10, cr.bottom - 10 }; fill(dc, &lo, RGB(48, 48, 48)); RECT lv = { cr.right - 12, 10, cr.right - 10, cr.bottom - 10 }; fill(dc, &lv, RGB(48, 48, 48));
        char text[3000]; int have = 0; for (int k = 0; k < g_ncells; k++) have += g_cells[k].has_script;
        _snprintf(text, sizeof text, "%s\n\nThis card: %s, %d of %d effects captured.  NDI: %s", ABOUT_TEXT, g_gen ? "Toaster 4000, Toaster 3.1 effects" : "original Toaster, Toaster 2.0 effects", have, g_ncells, ndi_status());
        RECT t = { 28, 24, cr.right - 28, cr.bottom - 24 }; label(dc, &t, text, RGB(10, 10, 10), g_font, DT_LEFT | DT_WORDBREAK);
        EndPaint(hwnd, &ps); return 0;
    }
    case WM_LBUTTONDOWN: case WM_KEYDOWN: ShowWindow(hwnd, SW_HIDE); return 0;
    case WM_CLOSE: ShowWindow(hwnd, SW_HIDE); return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}
static void show_about(HWND owner) {
    if (!g_about) {
        WNDCLASSA wc; memset(&wc, 0, sizeof wc); wc.lpfnWndProc = aboutproc; wc.lpszClassName = "NTAbout"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); RegisterClassA(&wc);
        RECT or; GetWindowRect(owner, &or);
        g_about = CreateWindowExA(WS_EX_TOOLWINDOW, "NTAbout", "About NT-Toaster", WS_POPUP | WS_CAPTION | WS_SYSMENU, or.left + 420, or.top + 120, 900, 620, owner, NULL, NULL, NULL);
    }
    InvalidateRect(g_about, NULL, FALSE);
    ShowWindow(g_about, IsWindowVisible(g_about) ? SW_HIDE : SW_SHOW);
}

/* ---- the Program window: Program alone, for a second monitor or a projector */
static int g_out_full[2]; static RECT g_out_restore[2];
static int outidx(HWND w) { return w == g_prevwnd; }   /* 0 Program, 1 Preview */

static void out_fullscreen(HWND w, int on) {
    int k = outidx(w);
    if (!w || on == g_out_full[k]) return;
    if (on) {
        GetWindowRect(w, &g_out_restore[k]);
        MONITORINFO mi; mi.cbSize = sizeof mi; GetMonitorInfoA(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrA(w, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(w, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrA(w, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(w, HWND_NOTOPMOST, g_out_restore[k].left, g_out_restore[k].top, g_out_restore[k].right - g_out_restore[k].left, g_out_restore[k].bottom - g_out_restore[k].top, SWP_FRAMECHANGED);
    }
    g_out_full[k] = on;
}

static LRESULT CALLBACK outproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps);
        RECT cr; GetClientRect(hwnd, &cr);
        int w = cr.right, h = cr.bottom, pw = w, ph = w * 3 / 4;         /* the picture is 4:3 */
        if (ph > h) { ph = h; pw = h * 4 / 3; }
        RECT pic = { (w - pw) / 2, (h - ph) / 2, (w - pw) / 2 + pw, (h - ph) / 2 + ph };
        RECT a = { 0, 0, w, pic.top }, b = { 0, pic.bottom, w, h }, c = { 0, pic.top, pic.left, pic.bottom }, d = { pic.right, pic.top, w, pic.bottom };
        FillRect(dc, &a, (HBRUSH)GetStockObject(BLACK_BRUSH)); FillRect(dc, &b, (HBRUSH)GetStockObject(BLACK_BRUSH));
        FillRect(dc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH)); FillRect(dc, &d, (HBRUSH)GetStockObject(BLACK_BRUSH));
        blit_pic(dc, &pic, outidx(hwnd) ? g_show_prev : g_show_prog);
        EndPaint(hwnd, &ps); return 0;
    }
    case WM_LBUTTONDBLCLK: out_fullscreen(hwnd, !g_out_full[outidx(hwnd)]); return 0;
    case WM_KEYDOWN:
        if (wp == VK_F11) { out_fullscreen(hwnd, !g_out_full[outidx(hwnd)]); return 0; }
        if (wp == VK_ESCAPE) { if (g_out_full[outidx(hwnd)]) out_fullscreen(hwnd, 0); else ShowWindow(hwnd, SW_HIDE); return 0; }
        return SendMessageA(g_hwnd, msg, wp, lp);       /* the switcher's keys work here too */
    case WM_CLOSE: out_fullscreen(hwnd, 0); ShowWindow(hwnd, SW_HIDE); return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void toggle_win(HWND w) {
    if (!w) return;
    if (IsWindowVisible(w)) { out_fullscreen(w, 0); ShowWindow(w, SW_HIDE); }
    else ShowWindow(w, SW_SHOWNOACTIVATE);
}

/* ---- the output menus (right-click on Program or Preview): the same commands as the Output menu */
static void output_menu(HWND hwnd, int preview, int x, int y) {
    HMENU m = CreatePopupMenu();
    if (preview) {
        AppendMenuA(m, MF_STRING | ((g_prevwnd && IsWindowVisible(g_prevwnd)) ? MF_CHECKED : 0), M_PREVWIN, "Preview in its own &window\tShift+O");
    } else {
        char t[64];
        AppendMenuA(m, MF_STRING | ((g_outwnd && IsWindowVisible(g_outwnd)) ? MF_CHECKED : 0), M_OUTWIN, "Program in its own &window\tO");
        if (g_rec.on) _snprintf(t, sizeof t, "Stop &recording (%u:%02u)\tF9", g_rec.frames / 30 / 60, g_rec.frames / 30 % 60); else strcpy(t, "&Record Program\tF9");
        AppendMenuA(m, MF_STRING | (g_rec.on ? MF_CHECKED : 0), M_REC, t);
        if (g_stream.on) _snprintf(t, sizeof t, "Stop &streaming (%u:%02u)\tF10", g_stream.frames / 30 / 60, g_stream.frames / 30 % 60); else strcpy(t, "&Stream Program\tF10");
        AppendMenuA(m, MF_STRING | (g_stream.on ? MF_CHECKED : 0), M_STREAM, t);
        AppendMenuA(m, MF_STRING, M_STREAM_SET, "Stream &address...");
        AppendMenuA(m, MF_STRING | (g_ndi_out ? MF_CHECKED : 0) | (ndi_available() ? 0 : MF_GRAYED), M_NDI, "&NDI output");
        AppendMenuA(m, MF_SEPARATOR, 0, NULL);
        AppendMenuA(m, MF_STRING | (g_sound ? MF_CHECKED : 0), M_SOUND, "S&ound\tA");
        AppendMenuA(m, MF_STRING | (g_hold_sound ? MF_CHECKED : 0), M_HOLDSND, "&Hold sound on the old source until a transition ends");
    }
    POINT pt = { x, y }; ClientToScreen(hwnd, &pt);
    TrackPopupMenu(m, TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, hwnd, NULL);   /* the choice arrives as WM_COMMAND */
    DestroyMenu(m);
}

/* ---- the input source menu (right-click on a tile) */
static void source_menu(HWND hwnd, int n, int x, int y) {
    static char vdev[16][128], adev[16][128], ndis[16][128];
    int nv = list_dshow(vdev, 16, 0), na = list_dshow(adev, 16, 1);
    int nn = ndi_available() ? ndi_find_sources(ndis, 16, 1500) : 0;
    HMENU m = CreatePopupMenu(), cam = CreatePopupMenu(), snd = CreatePopupMenu(), ndi = CreatePopupMenu();
    AppendMenuA(m, MF_STRING, 1, "Open a video or picture file...");
    AppendMenuA(m, MF_STRING, 2, "Network stream (URL)...");
    AppendMenuA(m, MF_STRING, 3, "Desktop (screen capture)");
    AppendMenuA(m, MF_STRING, 4, "A window (by title)...");
    for (int k = 0; k < nv; k++) AppendMenuA(cam, MF_STRING, 100 + k, vdev[k]);
    if (!nv) AppendMenuA(cam, MF_STRING | MF_GRAYED, 0, "(no capture devices found)");
    AppendMenuA(m, MF_POPUP, (UINT_PTR)cam, "Camera or capture device");
    AppendMenuA(snd, MF_STRING | (g_in[n].adev[0] ? 0 : MF_CHECKED), 200, "(none)");
    for (int k = 0; k < na; k++) AppendMenuA(snd, MF_STRING | (!strcmp(g_in[n].adev, adev[k]) ? MF_CHECKED : 0), 201 + k, adev[k]);
    AppendMenuA(m, MF_POPUP, (UINT_PTR)snd, "Sound for the camera from");
    for (int k = 0; k < nn; k++) AppendMenuA(ndi, MF_STRING, 300 + k, ndis[k]);
    if (!nn) AppendMenuA(ndi, MF_STRING | MF_GRAYED, 0, ndi_available() ? "(no NDI sources on the network)" : ndi_status());
    AppendMenuA(m, MF_POPUP, (UINT_PTR)ndi, "NDI source");
    AppendMenuA(m, MF_SEPARATOR, 0, NULL);
    AppendMenuA(m, MF_STRING, 9, "Unplug");
    POINT pt = { x, y }; ClientToScreen(hwnd, &pt);
    int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(m);
    char buf[600];
    if (id == 1) {
        OPENFILENAMEA o; memset(&o, 0, sizeof o); buf[0] = 0;
        o.lStructSize = sizeof o; o.hwndOwner = hwnd; o.lpstrFile = buf; o.nMaxFile = sizeof buf; o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
        o.lpstrFilter = "Video and pictures\0*.mp4;*.mov;*.avi;*.mkv;*.mpg;*.mpeg;*.m4v;*.webm;*.ts;*.wmv;*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif\0All files\0*.*\0";
        if (GetOpenFileNameA(&o)) set_input_source(n, buf);
    } else if (id == 2) {
        strcpy(buf, source_kind(g_in[n].src) == SRC_URL ? g_in[n].src : "srt://");
        if (prompt_text(hwnd, "Network stream", "Address of the stream, e.g. srt://host:9000, rtmp://host/app/key, rtsp://camera/stream, http://host/live.m3u8", buf, sizeof buf) && buf[0]) set_input_source(n, buf);
    } else if (id == 3) set_input_source(n, "desktop");
    else if (id == 4) {
        strcpy(buf, ""); char w[560];
        if (prompt_text(hwnd, "Window", "The title of the window to capture (as in its title bar)", buf, sizeof buf) && buf[0]) { _snprintf(w, sizeof w, "window:%s", buf); set_input_source(n, w); }
    } else if (id == 9) set_input_source(n, "");
    else if (id >= 100 && id < 100 + nv) { _snprintf(buf, sizeof buf, "dshow:%s", vdev[id - 100]); set_input_source(n, buf); }
    else if (id == 200) set_input_audio(n, "");
    else if (id > 200 && id <= 200 + na) set_input_audio(n, adev[id - 201]);
    else if (id >= 300 && id < 300 + nn) { _snprintf(buf, sizeof buf, "ndi:%s", ndis[id - 300]); set_input_source(n, buf); }
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: DragAcceptFiles(hwnd, TRUE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd, &ps); paint(hwnd, dc); EndPaint(hwnd, &ps); return 0; }
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp; POINT pt; DragQueryPoint(d, &pt);
        char path[MAX_PATH]; DragQueryFileA(d, 0, path, MAX_PATH); DragFinish(d);
        for (int i = 0; i < 4; i++) if (hit(&r_in[i], pt.x, pt.y)) set_input_source(i, path);
        return 0;
    }
    case WM_RBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        for (int i = 0; i < 4; i++) if (hit(&r_in[i], x, y)) source_menu(hwnd, i, x, y);
        if (hit(&r_prog, x, y) || hit(&r_ostat, x, y)) output_menu(hwnd, 0, x, y);
        else if (hit(&r_prevw, x, y)) output_menu(hwnd, 1, x, y);
        else { const hit_t *h = panel_hit(x, y); if (h && (h->kind == H_BUSP || h->kind == H_BUSV) && (h->arg == BUS_DV1 || h->arg == BUS_DV2)) fs_menu(hwnd, h->arg - BUS_DV1, x, y); }
        return 0;
    }
    case WM_INITMENUPOPUP: menu_sync(); return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case M_REC: toggle_record(); break;
        case M_STREAM: toggle_stream(hwnd); break;
        case M_STREAM_SET: if (ask_stream_url(hwnd)) status("Stream address: %s", g_stream_url); break;
        case M_OUTWIN: toggle_win(g_outwnd); break;
        case M_PREVWIN: toggle_win(g_prevwnd); break;
        case M_HOLDSND: g_hold_sound = !g_hold_sound; ini_set("hold_sound", g_hold_sound ? "1" : "0"); break;
        case M_NDI: ndi_out_toggle(); break;
        case M_SOUND: g_sound = !g_sound; break;
        case M_QUIT: PostQuitMessage(0); break;
        case M_TAKE: do_take(); break;
        case M_AUTO: do_auto(); break;
        case M_BKGP: set_bus(0, BUS_BKG); break;
        case M_BKGV: set_bus(1, BUS_BKG); break;
        case M_FREEZE: do_freeze(); break;
        case M_FSLOAD1: fs_load(hwnd, 0); break; case M_FSLOAD2: fs_load(hwnd, 1); break;
        case M_FSSAVE1: fs_save(hwnd, 0); break; case M_FSSAVE2: fs_save(hwnd, 1); break;
        case M_CARD20: set_card(0); break;
        case M_CARD40: set_card(1); break;
        case M_SCALE1: set_scale(hwnd, 1); break;
        case M_SCALE2: set_scale(hwnd, 2); break;
        case M_TIPS: g_tips = !g_tips; ini_set("tips", g_tips ? "1" : "0"); break;
        case M_TV: case M_SQUARE: g_tv = LOWORD(wp) == M_TV; ini_set("aspect", g_tv ? "tv" : "square"); set_scale(hwnd, g_scale); break;
        case M_ABOUT: show_about(hwnd); break;
        }
        return 0;
    case WM_MOUSELEAVE: g_tip_on = 0; g_tip[0] = 0; return 0;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        g_tip_on = 0;
        for (int k = 0; k < 4; k++) if (hit(&r_in[k], x, y)) set_bus(1, k + 1);        /* click a tile: put it on Preview */
        const hit_t *h = panel_hit(x, y);
        if (!h) return 0;
        switch (h->kind) {
        case H_CELL: if (g_page * 32 + h->arg < g_ncells) select_cell(g_page * 32 + h->arg); break;
        case H_TAB: g_page = h->arg; break;
        case H_BUSP: set_bus(0, h->arg); break;
        case H_BUSV: set_bus(1, h->arg); break;
        case H_TAKE: do_take(); break;
        case H_AUTO: do_auto(); break;
        case H_SPD: set_speed("SMF"[h->arg]); break;
        case H_DEAD: status("%s: %s", pd()->dead[h->arg].name, pd()->dead[h->arg].what); break;
        case H_FREEZE: do_freeze(); break;
        case H_FSLOAD: fs_load(hwnd, 0); break;
        case H_FSSAVE: fs_save(hwnd, 0); break;
        case H_TBAR:
            if (g_fxpos < 0) {
                if (!g_tfx && g_sel < 0) {             /* no effect chosen: the bar does Smooth Fade (2.0: A48) or the first captured effect */
                    int pick = -1;
                    for (int k = 0; k < g_ncells && pick < 0; k++) if (!g_gen && !strcmp(g_cells[k].cell, "A48") && g_cells[k].has_script) pick = k;
                    for (int k = 0; k < g_ncells && pick < 0; k++) if (g_cells[k].has_script) pick = k;
                    if (pick >= 0) select_cell(pick);
                }
                if (g_tfx) { g_dragging = 1; SetCapture(hwnd); tbar_from_mouse(y); }
            }
            break;
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (g_dragging) { tbar_from_mouse(GET_Y_LPARAM(lp)); g_tip_on = 0; }
        else if (g_tips) { track_tip(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); g_tip_on = 1; }
        return 0;
    case WM_LBUTTONUP: if (g_dragging) { g_dragging = 0; ReleaseCapture(); } return 0;
    case WM_KEYDOWN:
        switch (wp) {
        case '1': case '2': case '3': case '4': set_bus(0, (int)wp - '0'); break;
        case 'Q': set_bus(1, 1); break; case 'W': set_bus(1, 2); break; case 'E': set_bus(1, 3); break; case 'R': set_bus(1, 4); break;
        case 'B': set_bus(0, BUS_BKG); break; case 'N': set_bus(1, BUS_BKG); break;
        case '5': set_bus(0, BUS_DV1); break; case '6': set_bus(0, BUS_DV2); break; case 'T': set_bus(1, BUS_DV1); break; case 'Y': set_bus(1, BUS_DV2); break;
        case 'Z': do_freeze(); break;
        case VK_RETURN: do_take(); break; case VK_SPACE: do_auto(); break;
        case 'S': set_speed('S'); break; case 'M': set_speed('M'); break; case 'F': set_speed('F'); break;
        case 'A': g_sound = !g_sound; break;
        case 'C': set_card(!g_gen); break;
        case 'O': toggle_win(GetKeyState(VK_SHIFT) < 0 ? g_prevwnd : g_outwnd); break;
        case VK_F1: show_about(hwnd); break;
        case VK_F9: toggle_record(); break;
        case VK_F10: toggle_stream(hwnd); break;
        case VK_PRIOR: g_page = (g_page + pages() - 1) % pages(); break; case VK_NEXT: g_page = (g_page + 1) % pages(); break;
        case VK_ESCAPE: PostQuitMessage(0); break;
        }
        return 0;
    case WM_SYSKEYDOWN: if (wp == VK_F10) { toggle_stream(hwnd); return 0; } break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void set_scale(HWND hwnd, int sc) {
    if (sc < 1 || sc > 2) return;
    g_scale = sc; layout();
    RECT wr = { 0, 0, g_winw, g_winh }; AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX, TRUE);
    SetWindowPos(hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(hwnd, NULL, FALSE);
    char v[4]; _snprintf(v, sizeof v, "%d", sc); ini_set("scale", v);
}

static void first_file_in(const char *dir, char *out) {
    char pat[MAX_PATH]; WIN32_FIND_DATAA fd; out[0] = 0;
    _snprintf(pat, sizeof pat, "%s\\*", dir);
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { strcpy(out, dir); break; } } while (FindNextFileA(h, &fd));   /* use the folder itself as the source */
    FindClose(h);
}

static int pick_scripted(int nth) {                       /* the nth cell (0-based) that has a recording, or -1 */
    for (int k = 0; k < g_ncells; k++) if (g_cells[k].has_script && nth-- == 0) return k;
    return -1;
}
static int cell_named(const char *name) {
    for (int k = 0; k < g_ncells; k++) if (g_cells[k].has_script && !strcmp(g_cells[k].cell, name)) return k;
    return -1;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show) {
    (void)prev; (void)cmdline;
    char init_in[4][512] = { "", "", "", "" };
    int start_gen = 0;
    { HMODULE u = GetModuleHandleA("user32.dll");   /* a pixel of ours is a pixel of the screen's: never let Windows stretch the window */
      BOOL (WINAPI *setctx)(HANDLE) = u ? (BOOL (WINAPI *)(HANDLE))GetProcAddress(u, "SetProcessDpiAwarenessContext") : NULL;
      if (setctx) setctx((HANDLE)-4 /* PER_MONITOR_AWARE_V2 */); else SetProcessDPIAware(); }
    GetModuleFileNameA(NULL, g_exedir, MAX_PATH);
    { char *sl = strrchr(g_exedir, '\\'); if (sl) *sl = 0; }
    _snprintf(g_ini, sizeof g_ini, "%s\\..\\nt-toaster.ini", g_exedir);
    { char probe[MAX_PATH]; _snprintf(probe, sizeof probe, "%s\\..\\build.bat", g_exedir); if (GetFileAttributesA(probe) == INVALID_FILE_ATTRIBUTES) _snprintf(g_ini, sizeof g_ini, "%s\\nt-toaster.ini", g_exedir); }
    ini_get("stream_url", g_stream_url, sizeof g_stream_url, "");
    { char v[8]; ini_get("scale", v, sizeof v, "0"); g_scale = atoi(v); ini_get("tips", v, sizeof v, "1"); g_tips = atoi(v) != 0; ini_get("aspect", v, sizeof v, "tv"); g_tv = strcmp(v, "square") != 0; ini_get("hold_sound", v, sizeof v, "0"); g_hold_sound = atoi(v) != 0; ini_get("dv1", g_dvfile[0], MAX_PATH, ""); ini_get("dv2", g_dvfile[1], MAX_PATH, ""); }
    for (int n = 0; n < 4; n++) { char key[12]; _snprintf(key, sizeof key, "in%d", n + 1); ini_get(key, init_in[n], sizeof init_in[n], ""); _snprintf(key, sizeof key, "in%d_audio", n + 1); ini_get(key, g_in[n].adev, sizeof g_in[n].adev, ""); }
    for (int i = 1; i < __argc; i++) {
        if (!strcmp(__argv[i], "--scripts") && i + 1 < __argc) strcpy(g_scripts_root, __argv[++i]);
        else if (!strcmp(__argv[i], "--ffmpeg") && i + 1 < __argc) strcpy(g_ffmpeg, __argv[++i]);
        else if (!strcmp(__argv[i], "--recordings") && i + 1 < __argc) strcpy(g_recdir, __argv[++i]);
        else if (!strcmp(__argv[i], "--selftest") && i + 1 < __argc) g_selftest = atof(__argv[++i]);
        else if (!strcmp(__argv[i], "--snapshot") && i + 1 < __argc) strcpy(g_snap, __argv[++i]);
        else if (!strcmp(__argv[i], "--card") && i + 1 < __argc) start_gen = !strcmp(__argv[++i], "4000");
        else if (!strcmp(__argv[i], "--stream") && i + 1 < __argc) strncpy(g_stream_url, __argv[++i], sizeof g_stream_url - 1);
        else if (!strcmp(__argv[i], "--mute")) g_sound = 0;
        else if (!strcmp(__argv[i], "--scale") && i + 1 < __argc) g_scale = atoi(__argv[++i]);
        else if (!strcmp(__argv[i], "--aspect") && i + 1 < __argc) g_tv = strcmp(__argv[++i], "square") != 0;
        else if (!strcmp(__argv[i], "--dv1") && i + 1 < __argc) strncpy(g_dvfile[0], __argv[++i], MAX_PATH - 1);
        else if (!strcmp(__argv[i], "--dv2") && i + 1 < __argc) strncpy(g_dvfile[1], __argv[++i], MAX_PATH - 1);
        else if (!strcmp(__argv[i], "--fx1") && i + 1 < __argc) strncpy(g_fx1, __argv[++i], 7);
        else if (!strcmp(__argv[i], "--main") && i + 1 < __argc) g_main = atoi(__argv[++i]);
        else if (!strcmp(__argv[i], "--prev") && i + 1 < __argc) g_prev = atoi(__argv[++i]);
        else if (!strncmp(__argv[i], "--in", 4) && __argv[i][4] >= '1' && __argv[i][4] <= '4' && i + 1 < __argc) { int n = __argv[i][4] - '1'; strncpy(init_in[n], __argv[++i], sizeof init_in[n] - 1); }
    }
    if (g_main < 1 || g_main > BUS_BKG) g_main = 1;
    if (g_prev < 1 || g_prev > BUS_BKG) g_prev = 2;
    for (int n = 0; n < 4; n++) {                         /* default inputs: the demo media folders */
        if (!init_in[n][0]) { char d[MAX_PATH]; _snprintf(d, sizeof d, "C:\\claude\\toaster\\demo\\media\\Input %d", n + 1); first_file_in(d, init_in[n]); }
    }
    WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
    InitializeCriticalSection(&g_spawn_lock); InitializeCriticalSection(&g_ndi_lock);

    g_show_prog = (tc_rgba *)calloc(NPIX, 4); g_show_prev = (tc_rgba *)calloc(NPIX, 4); g_ndi_frame = (tc_rgba *)calloc(NPIX, 4);
    for (int n = 0; n < 4; n++) {
        g_inpic[n] = (tc_rgba *)malloc(NPIX * 4); g_show_in[n] = (tc_rgba *)calloc(NPIX, 4);
        for (size_t i = 0; i < NPIX; i++) g_inpic[n][i] = 0xFF000000u;
        InitializeCriticalSection(&g_in[n].lock); InitializeCriticalSection(&g_in[n].alock);
        g_in[n].latest = (tc_rgba *)malloc(NPIX * 4);
        g_in[n].ring = (unsigned char *)calloc(RING_BYTES, 1);
        for (size_t i = 0; i < NPIX; i++) g_in[n].latest[i] = 0xFF000000u;
        strcpy(g_in[n].src, init_in[n]);
    }
    set_card(start_gen);
    for (int k = 0; k < 2; k++) if (g_dvfile[k][0]) fs_load_file(k, g_dvfile[k], 0);   /* the framestores from last time, or --dv1 / --dv2 */
    if (!g_ncells && g_selftest <= 0) MessageBoxA(NULL, "The grid file was not found (run mkassets.py): the grid will be empty.", "NT-Toaster", MB_OK);
    { BITMAPINFO bi; memset(&bi, 0, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = PANEL_W; bi.bmiHeader.biHeight = -PANEL_H;
      bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
      HDC sdc = GetDC(NULL); g_pdc = CreateCompatibleDC(sdc); g_pbmp = CreateDIBSection(g_pdc, &bi, DIB_RGB_COLORS, (void **)&g_pbits, NULL, 0); SelectObject(g_pdc, g_pbmp);
      bi.bmiHeader.biHeight = -TV_H; g_tvdc = CreateCompatibleDC(sdc); g_tvbmp = CreateDIBSection(g_tvdc, &bi, DIB_RGB_COLORS, (void **)&g_tvbits, NULL, 0); SelectObject(g_tvdc, g_tvbmp); ReleaseDC(NULL, sdc); }
    for (int n = 0; n < 4; n++) g_in[n].thread = CreateThread(NULL, 0, input_thread, &g_in[n], 0, NULL);
    HANDLE mixer = CreateThread(NULL, 0, mixer_thread, NULL, 0, NULL);

    WNDCLASSA wc; memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc = wndproc; wc.hInstance = inst; wc.lpszClassName = "NTToaster"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassA(&wc);
    WNDCLASSA oc; memset(&oc, 0, sizeof oc);
    oc.lpfnWndProc = outproc; oc.hInstance = inst; oc.lpszClassName = "NTToasterOut"; oc.hCursor = LoadCursor(NULL, IDC_ARROW); oc.style = CS_DBLCLKS;
    RegisterClassA(&oc);
    if (g_scale != 1 && g_scale != 2) g_scale = scale_fits(2) ? 2 : 1;     /* as big as the screen allows, in whole pixels */
    layout();
    g_menu = build_menu();
    RECT wr = { 0, 0, g_winw, g_winh }; AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX, TRUE);
    HWND hwnd = CreateWindowA("NTToaster", "NT-Toaster", WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX,
                              CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top, NULL, g_menu, inst, NULL);
    g_hwnd = hwnd;
    g_outwnd = CreateWindowA("NTToasterOut", "NT-Toaster Program", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 800, 640, NULL, NULL, inst, NULL);
    g_prevwnd = CreateWindowA("NTToasterOut", "NT-Toaster Preview", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 800, 640, NULL, NULL, inst, NULL);
    g_font = CreateFontA(16, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_small = CreateFontA(13, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_big = CreateFontA(24, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
    g_pfont = CreateFontA(11, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, "Segoe UI");
    ShowWindow(hwnd, show); UpdateWindow(hwnd);

    LARGE_INTEGER freq, now, start; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&start);
    double period = 1001.0 / 60000.0, next = 0;
    int stage = 0; float peak_seen = 0; unsigned rec_frames = 0, strm_frames = 0; char rec_file[MAX_PATH] = "";
    double last_scan = 0;
    for (;;) {
        MSG msg; int quit = 0;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { if (msg.message == WM_QUIT) quit = 1; TranslateMessage(&msg); DispatchMessageA(&msg); }
        if (quit) break;
        QueryPerformanceCounter(&now);
        double t = (double)(now.QuadPart - start.QuadPart) / (double)freq.QuadPart;
        if (g_selftest > 0) {                             /* unattended check: record (and stream), AUTO an effect, scrub another with the T-bar, fade to background */
            char f[MAX_PATH];
            if (g_peak > peak_seen) peak_seen = g_peak;
            if (stage == 0 && t > 1.0 && !g_ndi_out && ndi_available()) ndi_out_toggle();
            if (stage == 0 && t > 3.0) { int a = g_fx1[0] ? cell_named(g_fx1) : g_gen ? pick_scripted(0) : cell_named("A21"); if (a >= 0) select_cell(a); rec_start(); if (g_stream_url[0]) stream_start(); stage = 1; }
            if (stage == 1 && t > 3.6) { if (g_snap[0]) { _snprintf(f, sizeof f, "%s-1-idle.bmp", g_snap); snapshot(hwnd, f); } stage = 2; }
            if (stage == 2 && t > 4.0) { do_auto(); stage = 3; }
            if (stage == 3 && t > 4.5) { if (g_snap[0]) { _snprintf(f, sizeof f, "%s-2-effect.bmp", g_snap); snapshot(hwnd, f); } stage = 4; }
            if (stage == 4 && g_holding && t > 6.0) do_auto();                                      /* a holding effect: take it off */
            if (stage == 4 && t > 7.0 && !busy()) {       /* the first effect is over (however long it ran): restart the clock at 7 s */
                int a = g_gen ? pick_scripted(1) : cell_named("A33"); if (a >= 0) select_cell(a);
                start.QuadPart = now.QuadPart - (LONGLONG)(7.0 * (double)freq.QuadPart); next -= t - 7.0; t = 7.0; stage = 5;
            }
            if (stage == 5 && t > 7.5) { if (!g_tfx) stage = 10; else { g_dragging = 1; g_tbar = (t - 7.5) / 2.0 * 0.6; if (g_tbar >= 0.6) { g_tbar = 0.6; stage = 6; } } }   /* pull to 60 % */
            if (stage == 6 && t > 9.8) { if (g_snap[0]) { _snprintf(f, sizeof f, "%s-3-tbar60.bmp", g_snap); snapshot(hwnd, f); } stage = 7; }
            if (stage == 7) { g_tbar = 0.6 - (t - 9.8) / 1.0 * 0.35; if (g_tbar <= 0.25) { g_tbar = 0.25; stage = 8; } }                               /* back to 25 % */
            if (stage == 8 && t > 11.2) { if (g_snap[0]) { _snprintf(f, sizeof f, "%s-4-tbar25.bmp", g_snap); snapshot(hwnd, f); } stage = 9; }
            if (stage == 9) { g_tbar = 0.25 + (t - 11.2) / 1.0 * 0.75; if (g_tbar >= 1.0) { g_tbar = 1.0; g_dragging = 0; stage = 10; } }              /* down to the end, release */
            if (stage == 10 && t > 13.2) { if (g_snap[0]) { _snprintf(f, sizeof f, "%s-5-done.bmp", g_snap); snapshot(hwnd, f); } set_bus(1, BUS_BKG); stage = 11; }
            if (stage == 11 && t > 13.8) { do_auto(); stage = 12; }                                                                                   /* the same effect, to the background */
            if (stage == 12 && g_holding && t > 15.0) do_auto();
            if (stage == 12 && t > 14.3 && !busy()) { if (g_snap[0]) { _snprintf(f, sizeof f, "%s-6-background.bmp", g_snap); snapshot(hwnd, f); } stage = 13; }
            if (t > g_selftest && (stage == 13 || t > g_selftest + 30)) {
                rec_frames = g_rec.frames; strm_frames = g_stream.frames; strcpy(rec_file, g_rec.target); sink_stop(&g_rec); sink_stop(&g_stream);
                if (g_snap[0]) {
                    _snprintf(f, sizeof f, "%s-stats.txt", g_snap);
                    FILE *o = fopen(f, "w");
                    if (o) {
                        fprintf(o, "card %s  fields %u frames %u seconds %.2f  main %d preview %d  stage %d\n", g_gen ? "4000" : "original", g_fields, g_frames, t, g_main, g_prev, stage);
                        for (int n = 0; n < 4; n++) fprintf(o, "input %d: %s  video frames %u, sound bytes %llu, gain %.2f  %s\n", n + 1, g_in[n].src, g_in[n].serial, g_in[n].abytes, g_gain[n], g_in[n].note);
                        fprintf(o, "mixer: %llu sample frames written to the sound device, peak level seen %.3f\n", g_audio_played, peak_seen);
                        fprintf(o, "recording: %u frames to %s; %llu sound bytes queued, %llu sent (%.2f s)\n", rec_frames, rec_file, g_rec.abytes, g_rec.asent, (double)g_rec.asent / 192000.0);
                        fprintf(o, "stream: %u frames to %s; %llu sound bytes sent\n", strm_frames, g_stream.target, g_stream.asent);
                        fprintf(o, "ndi: %s\n", ndi_status());
                        fprintf(o, "status: %s\n", g_status);
                        fclose(o);
                    }
                }
                break;
            }
        }
        if ((t - last_scan > 10 || t < last_scan) && !busy()) {   /* effects captured while we run light up by themselves */
            last_scan = t; scan_scripts();
            if (g_gen && !g_cut) { char cp[MAX_PATH]; _snprintf(cp, sizeof cp, "%s\\_cut.fxs", g_scripts); g_cut = tc_fx_load_file(cp); if (g_cut) request_cut(); }
        }
        int painted = 0, guard = 0;
        while (t >= next && guard++ < 4) { if (engine_field()) painted = 1; next += period; }
        if (t - next > 0.5) next = t;                     /* fell far behind (window dragged): resynchronise */
        if (painted) {
            InvalidateRect(hwnd, NULL, FALSE); UpdateWindow(hwnd);
            if (g_outwnd && IsWindowVisible(g_outwnd)) { InvalidateRect(g_outwnd, NULL, FALSE); UpdateWindow(g_outwnd); }
            if (g_prevwnd && IsWindowVisible(g_prevwnd)) { InvalidateRect(g_prevwnd, NULL, FALSE); UpdateWindow(g_prevwnd); }
        }
        else Sleep(1);
    }
    sink_stop(&g_rec); sink_stop(&g_stream);
    EnterCriticalSection(&g_ndi_lock); if (g_ndi_out) { ndi_send_close(g_ndi_out); g_ndi_out = NULL; } LeaveCriticalSection(&g_ndi_lock);
    g_audio_stop = 1;
    for (int n = 0; n < 4; n++) { g_in[n].stop = 1; if (g_in[n].process) TerminateProcess(g_in[n].process, 0); }
    for (int n = 0; n < 4; n++) WaitForSingleObject(g_in[n].thread, 1500);
    WaitForSingleObject(mixer, 1000);
    return 0;
}
