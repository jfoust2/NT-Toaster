/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster — remote control: the Switcher's ARexx verbs over a socket or a serial port.
 *
 * Two framings share one connection, told apart by the first byte of each command:
 *
 *   Plain lines.  One command per line, words separated by spaces or commas, double quotes group a
 *     word with spaces ("IN 3 C:\clips\my file.mp4").  Answers are one line: OK, OK <result>, or
 *     ERR <reason>; a binary or multi-line answer is "OK <bytes>" followed by exactly that many bytes.
 *     This is what a script, PowerShell, a batch file or the nttoaster.py helper speaks.
 *
 *   ToastMaster.  The 1991 serial protocol of ToastMaster (tmx.c, A. D. Levine; the Amiga end of the
 *     Mac/PC - Toaster pair, 9600 8N1): ESC <ARexx call, arguments separated by commas> GS is a
 *     Switcher command, answered ESC NAK (failure) or ESC [result] ACK; SUB <host command line> EM is a
 *     ToastMaster command (sw, put, get, cd, pwd, dir, dos, delete, cc, beep, done, restart, switcher),
 *     "ToastMaster> " is the prompt sent at connection and after every host command.  put sends a text
 *     file ending in FS (0x1C), get returns one ending in FS LF (CAN aborts it).  John Foust's 1991
 *     "Video Toaster Switcher for Windows" (Visual Basic 1.0, Windows 3.0) speaks exactly this, and so
 *     does the Python emulator of the Amiga side.  A sized form, "put name size" / "get" answering with
 *     a size, carries binary files (framestores, pictures) on top of it.
 *
 * The file verbs (DIR CD PWD DELETE PUT GET TYPE) live in a sandbox: the NT-Toaster data folder, with
 * framestores\, media\ and recordings\ beneath it.  Reads anywhere inside it, writes only into those
 * three folders.  A picture put into framestores\ is converted to a Toaster framestore file by the
 * shell (ffmpeg decodes it, libtoastercard digitises it).  GET also knows some virtual files that are
 * made on the spot: program.png / .bmp / .ppm, preview.*, panel.bmp (the Switcher screen), dv1.fs,
 * dv2.fs (the banks as framestore files) and status.txt.
 *
 * Everything that changes or reads the Switcher's state is executed by the shell on its UI thread
 * (shell_remote, reached by SendMessage), one command at a time, so a remote command is a mouse click. */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>
#include "remote.h"

enum { ESC = 0x1B, GS = 0x1D, SUB = 0x1A, EM = 0x19, FS = 0x1C, CAN = 0x18, ACK = 0x06, NAK = 0x15, BEL = 0x07 };
#define BUFLEN 256                               /* tmx.c's unit buffer */
#define LINEMAX 2048
#define MAXCLIENTS 8

typedef struct conn {
    SOCKET s; HANDLE h;                          /* a socket or a serial port */
    unsigned char rbuf[1024]; int rh, rt;
    char cwd[MAX_PATH];                          /* current folder relative to the root; "" = the root */
    int comment;                                 /* tmx.c's comment nesting in command units */
    int tm;                                      /* 1 once a ToastMaster unit has been seen (affects how GET/PUT answer) */
    int done;                                    /* a ToastMaster "done": close the link */
    char peer[64];
} conn_t;

static HWND g_hwnd;
static char g_root[MAX_PATH] = "";
static volatile LONG g_stop = 0, g_clients = 0, g_count = 0;
static SOCKET g_listener = INVALID_SOCKET;
static char g_desc[160] = "";
static char g_com[64] = "";
static const char *WRITABLE[] = { "framestores", "media", "recordings", NULL };

/* ------------------------------------------------------------------ bytes in and out */
static int c_read(conn_t *c, unsigned char *b, int n) {       /* blocks; > 0 bytes, or -1 when the link is gone */
    if (c->s != INVALID_SOCKET) { int r = recv(c->s, (char *)b, n, 0); return r <= 0 ? -1 : r; }
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(c->h, b, (DWORD)n, &got, NULL)) return -1;
        if (got) return (int)got;
        if (g_stop) return -1;
    }
}
static int c_write(conn_t *c, const void *b, int n) {
    const char *p = (const char *)b;
    while (n > 0) {
        int w;
        if (c->s != INVALID_SOCKET) w = send(c->s, p, n, 0);
        else { DWORD d = 0; w = WriteFile(c->h, p, (DWORD)n, &d, NULL) ? (int)d : -1; }
        if (w <= 0) return -1;
        p += w; n -= w;
    }
    return 0;
}
static int c_pending(conn_t *c) {                 /* a byte is waiting (for CAN while a file goes out) */
    if (c->rh < c->rt) return 1;
    if (c->s != INVALID_SOCKET) { u_long n = 0; ioctlsocket(c->s, FIONREAD, &n); return n > 0; }
    { COMSTAT st; DWORD err; return ClearCommError(c->h, &err, &st) && st.cbInQue > 0; }
}
static int c_getc(conn_t *c) {
    if (c->rh >= c->rt) { int r = c_read(c, c->rbuf, sizeof c->rbuf); if (r < 0) return -1; c->rh = 0; c->rt = r; }
    return c->rbuf[c->rh++];
}
static int c_getn(conn_t *c, unsigned char *out, size_t n) {   /* exactly n bytes */
    while (n) {
        if (c->rh >= c->rt) { int r = c_read(c, c->rbuf, sizeof c->rbuf); if (r < 0) return -1; c->rh = 0; c->rt = r; }
        size_t k = (size_t)(c->rt - c->rh); if (k > n) k = n;
        memcpy(out, c->rbuf + c->rh, k); c->rh += (int)k; out += k; n -= k;
    }
    return 0;
}
static void c_puts(conn_t *c, const char *s) { c_write(c, s, (int)strlen(s)); }
static void c_putc(conn_t *c, int ch) { unsigned char b = (unsigned char)ch; c_write(c, &b, 1); }

/* ------------------------------------------------------------------ the sandbox */
/* Join the client's folder and a name, normalise, and refuse anything that leaves the root. */
static int resolve(const conn_t *c, const char *name, char *out) {
    char tmp[MAX_PATH * 2], full[MAX_PATH];
    if (strchr(name, ':')) return -1;                                  /* no drive letters, no Amiga devices */
    if (name[0] == '/' || name[0] == '\\') _snprintf(tmp, sizeof tmp, "%s%s", g_root, name);
    else _snprintf(tmp, sizeof tmp, "%s\\%s%s%s", g_root, c->cwd, c->cwd[0] ? "\\" : "", name);
    for (char *p = tmp; *p; p++) if (*p == '/') *p = '\\';
    if (!GetFullPathNameA(tmp, MAX_PATH, full, NULL)) return -1;
    size_t rl = strlen(g_root);
    if (_strnicmp(full, g_root, rl) || (full[rl] && full[rl] != '\\')) return -1;
    { size_t n = strlen(full); while (n > rl && full[n - 1] == '\\') full[--n] = 0; }
    strcpy(out, full);
    return 0;
}
static const char *relative(const char *full) { size_t rl = strlen(g_root); return full[rl] == '\\' ? full + rl + 1 : full + rl; }
static int writable(const char *full) {                                /* inside framestores\, media\ or recordings\ */
    const char *r = relative(full);
    for (int k = 0; WRITABLE[k]; k++) {
        size_t n = strlen(WRITABLE[k]);
        if (!_strnicmp(r, WRITABLE[k], n) && r[n] == '\\' && r[n + 1]) return 1;
    }
    return 0;
}
static int is_dir(const char *p) { DWORD a = GetFileAttributesA(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static int is_file(const char *p) { DWORD a = GetFileAttributesA(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n < 0 || n > (64L << 20)) { fclose(f); return NULL; }
    char *b = (char *)malloc((size_t)n + 1);
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); return NULL; }
    fclose(f); b[n] = 0; *len = (size_t)n; return b;
}

/* A listing: folders first with a trailing backslash, then files with their size. */
static char *list_dir(const char *path, size_t *len) {
    char pat[MAX_PATH]; WIN32_FIND_DATAA fd; size_t cap = 4096, n = 0;
    char *out = (char *)malloc(cap);
    _snprintf(pat, sizeof pat, "%s\\*", path);
    for (int pass = 0; pass < 2; pass++) {
        HANDLE h = FindFirstFileA(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) break;
        do {
            int d = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (d != (pass == 0) || !strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            if (n + 320 > cap) { cap *= 2; out = (char *)realloc(out, cap); }
            if (d) n += (size_t)_snprintf(out + n, cap - n, "%s\\\n", fd.cFileName);
            else n += (size_t)_snprintf(out + n, cap - n, "%-32s %10llu\n", fd.cFileName, ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    out[n] = 0; *len = n;
    return out;
}

/* ------------------------------------------------------------------ asking the shell */
static int shell_call(int argc, char **argv, remote_req *r) {
    static __declspec(thread) char verb[64];                      /* the verb upper-cased, in writable memory (argv[0] may be a literal) */
    memset(r, 0, sizeof *r);
    r->argc = argc < REMOTE_MAXARGS ? argc : REMOTE_MAXARGS;
    for (int k = 0; k < r->argc; k++) r->argv[k] = argv[k];
    _snprintf(verb, sizeof verb, "%s", argv[0]);
    for (char *p = verb; *p; p++) *p = (char)toupper((unsigned char)*p);
    r->argv[0] = verb;
    InterlockedIncrement(&g_count);
    if (!g_hwnd || !IsWindow(g_hwnd)) { r->rc = 10; strcpy(r->reply, "the switcher is gone"); return 10; }
    SendMessageA(g_hwnd, WM_REMOTE, 0, (LPARAM)r);
    return r->rc;
}

/* ------------------------------------------------------------------ the verbs remote.c answers itself */
static const char HELP[] =
    "NT-Toaster remote.  One command per line; words separated by spaces or commas; \"quotes\" group a word.\n"
    "Answers: OK | OK <result> | ERR <reason>; a file or listing comes as 'OK <bytes>' then the bytes.\n"
    "Switcher (Toaster 2.0 ARexx): M001..M004 MDV1 MDV2 MBKG  P001..P004 PDV1 PDV2 PBKG  TAKE  AUTO  TBAR 0..512\n"
    "  SLOW MEDM FAST  FREZ LVID FVID  GRID A31  CHGR A..F  CKGD A31  RDGD A31 S|M|F  STAT MAIN|PREV|OVLY|FREZ|TEXT|TBAR|KEYM|CLIP|SPED|FCNT|KNUM\n"
    "  GOFX GOLD GOSA KEYP KEYN DOEN  FMLD n [bank]  FMSV n [name] [bank]  FMDL n  FMRN n name  FMXI n  FSCT  FSNM  WAIT frames  NOPR FRES\n"
    "NT-Toaster: IN n [source]  CARD 2000|4000  REC ON|OFF  STREAM ON|OFF|url  NDI ON|OFF  SOUND ON|OFF  STATUS  VERSION\n"
    "  STAT CARD|PAGE|CELL|NAME|IN1..IN4|REC|STREAM|NDI|FIELDS|CLIENTS\n"
    "Files (inside the data folder; writes only in framestores\\ media\\ recordings\\): DIR [path]  CD path  PWD  TYPE file  DELETE file\n"
    "  PUT file size  (then the bytes; a picture put into framestores\\ becomes a framestore file)\n"
    "  GET file  (also program.png|bmp|ppm  preview.*  panel.bmp  dv1.fs  dv2.fs  status.txt)\n"
    "ToastMaster framing (ESC cmd GS, SUB hostcmd EM) is accepted on the same connection.\n";

/* Split a plain line into words: blanks and commas separate, double quotes group. */
static int split_plain(char *s, char **argv, int max) {
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == '\t' || *s == ',') s++;
        if (!*s) break;
        if (*s == '"') { s++; argv[n++] = s; while (*s && *s != '"') s++; if (*s) *s++ = 0; }
        else { argv[n++] = s; while (*s && *s != ' ' && *s != '\t' && *s != ',') s++; if (*s) *s++ = 0; }
    }
    return n;
}
/* tmx.c's rexx(): arguments separated by commas, leading blanks dropped. */
static int split_rexx(char *s, char **argv, int max) {
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == '\t') s++;
        argv[n++] = s;
        while (*s && *s != ',') s++;
        if (*s) *s++ = 0;
    }
    return n;
}

typedef struct { int rc; char text[2048]; void *blob; size_t blob_len; } answer_t;
static void say(answer_t *a, int rc, const char *fmt, ...) { va_list ap; va_start(ap, fmt); a->rc = rc; _vsnprintf(a->text, sizeof a->text - 1, fmt, ap); va_end(ap); a->text[sizeof a->text - 1] = 0; }
static void give(answer_t *a, void *blob, size_t len) { a->rc = 0; a->text[0] = 0; a->blob = blob; a->blob_len = len; }

/* Receive a file for PUT. sized: exactly `size` bytes. Otherwise tmx.c's way: bytes until FS, with ESC/SUB
   units still honoured in the middle (they are executed, their bytes are not stored). */
static void toaster_unit(conn_t *c);
static void command_unit(conn_t *c);
static int receive_file(conn_t *c, const char *path, long size, int sized) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int ok = 1;
    if (sized) {
        unsigned char buf[8192]; long left = size;
        while (left > 0) {
            size_t k = left > (long)sizeof buf ? sizeof buf : (size_t)left;
            if (c_getn(c, buf, k) < 0) { ok = 0; break; }
            fwrite(buf, 1, k, f); left -= (long)k;
        }
    } else {
        for (;;) {
            int ch = c_getc(c);
            if (ch < 0) { ok = 0; break; }
            if (ch == FS) break;
            if (ch == ESC) { toaster_unit(c); continue; }
            if (ch == SUB) { command_unit(c); continue; }
            fputc(ch, f);
        }
    }
    fclose(f);
    if (!ok) DeleteFileA(path);
    return ok ? 0 : -1;
}

static void drain(conn_t *c, long n) { unsigned char buf[4096]; while (n > 0) { size_t k = n > (long)sizeof buf ? sizeof buf : (size_t)n; if (c_getn(c, buf, k) < 0) return; n -= (long)k; } }

/* After a PUT: a picture in framestores\ becomes a framestore file (the shell converts it). */
static void after_put(const char *full, answer_t *a) {
    const char *r = relative(full), *ext = strrchr(full, '.');
    if (!_strnicmp(r, "framestores\\", 12) && ext && (!_stricmp(ext, ".png") || !_stricmp(ext, ".jpg") || !_stricmp(ext, ".jpeg") || !_stricmp(ext, ".bmp") || !_stricmp(ext, ".tga") || !_stricmp(ext, ".gif") || !_stricmp(ext, ".tif") || !_stricmp(ext, ".tiff") || !_stricmp(ext, ".ppm") || !_stricmp(ext, ".webp"))) {
        remote_req q; char *av[2] = { "@IMPORT", (char *)full };
        shell_call(2, av, &q);
        if (q.rc) say(a, 10, "stored, but not converted: %s", q.reply);
        else say(a, 0, "%s", q.reply);
        return;
    }
    say(a, 0, "%s", r);
}

/* Execute one command (already split), answering into `a`. `argv[0]` is compared case-insensitively.
   `filev` says whether the file verbs are allowed on this channel. Returns 1 if the verb was consumed here. */
static int local_verb(conn_t *c, int argc, char **argv, int filev, answer_t *a) {
    const char *v = argv[0];
    if (!_stricmp(v, "HELP") || !_stricmp(v, "?")) { give(a, _strdup(HELP), strlen(HELP)); return 1; }
    if (!_stricmp(v, "WAIT")) {                                        /* the shell says how long; we sleep here, not on the UI thread */
        remote_req q; shell_call(argc, argv, &q);
        if (q.rc) { say(a, 10, "%s", q.reply); return 1; }
        int ms = atoi(q.reply); if (ms > 0 && ms < 600000) Sleep((DWORD)ms);
        say(a, 0, ""); return 1;
    }
    if (!filev) return 0;
    char full[MAX_PATH];
    if (!_stricmp(v, "PWD")) { say(a, 0, "\\%s", c->cwd); return 1; }
    if (!_stricmp(v, "CD")) {
        if (argc < 2 || !strcmp(argv[1], "\\") || !strcmp(argv[1], "/")) { c->cwd[0] = 0; say(a, 0, "\\"); return 1; }
        if (resolve(c, argv[1], full) || !is_dir(full)) { say(a, 10, "no such folder"); return 1; }
        strcpy(c->cwd, relative(full)); say(a, 0, "\\%s", c->cwd); return 1;
    }
    if (!_stricmp(v, "DIR") || !_stricmp(v, "LS")) {
        if (resolve(c, argc > 1 ? argv[1] : ".", full) || !is_dir(full)) { say(a, 10, "no such folder"); return 1; }
        size_t n; char *t = list_dir(full, &n); give(a, t, n); return 1;
    }
    if (!_stricmp(v, "TYPE") || !_stricmp(v, "CAT")) {
        if (argc < 2 || resolve(c, argv[1], full) || !is_file(full)) { say(a, 10, "no such file"); return 1; }
        size_t n; char *t = read_file(full, &n); if (!t) { say(a, 10, "cannot read it"); return 1; }
        give(a, t, n); return 1;
    }
    if (!_stricmp(v, "DELETE") || !_stricmp(v, "DEL") || !_stricmp(v, "RM")) {
        if (argc < 2 || resolve(c, argv[1], full) || !is_file(full)) { say(a, 10, "no such file"); return 1; }
        if (!writable(full)) { say(a, 10, "only files in framestores\\, media\\ and recordings\\ can be deleted"); return 1; }
        if (!DeleteFileA(full)) { say(a, 10, "could not delete it"); return 1; }
        say(a, 0, "deleted %s", relative(full)); return 1;
    }
    if (!_stricmp(v, "GET")) {
        if (argc < 2) { say(a, 10, "GET needs a file name"); return 1; }
        if (!resolve(c, argv[1], full) && is_file(full)) { size_t n; char *t = read_file(full, &n); if (!t) say(a, 10, "cannot read it"); else give(a, t, n); return 1; }
        remote_req q; char *av[2] = { "@GET", argv[1] };                 /* a virtual file: program.png, dv1.fs, status.txt ... */
        shell_call(2, av, &q);
        if (q.rc) { say(a, 10, "%s", q.reply[0] ? q.reply : "no such file"); return 1; }
        give(a, q.blob, q.blob_len); return 1;
    }
    if (!_stricmp(v, "PUT")) {
        long size = argc > 2 ? atol(argv[2]) : -1;
        const char *why = NULL;
        if (argc < 2) why = "PUT needs a file name";
        else if (resolve(c, argv[1], full)) why = "bad name";
        else if (is_dir(full)) why = "that is a folder";
        else if (!writable(full)) why = "files can only be put into framestores\\, media\\ and recordings\\";
        else if (size < 0 && !c->tm) why = "PUT file size (the bytes follow); the unsized form is for the ToastMaster framing";
        else if (size > (64L << 20)) why = "too big (64 MB at most)";
        if (why) { if (size > 0) drain(c, size); say(a, 10, "%s", why); return 1; }   /* the bytes were sent anyway: swallow them */
        { char parent[MAX_PATH]; strcpy(parent, full); char *sl = strrchr(parent, '\\'); if (sl) { *sl = 0; CreateDirectoryA(parent, NULL); } }
        if (receive_file(c, full, size, size >= 0)) { say(a, 10, "transfer failed"); return 1; }
        after_put(full, a); return 1;
    }
    return 0;
}

/* A Switcher command from any framing: local verbs first, then the shell. */
static void execute(conn_t *c, int argc, char **argv, int filev, answer_t *a) {
    memset(a, 0, sizeof *a);
    if (argc < 1 || !argv[0][0]) { say(a, 10, "empty command"); return; }
    if (local_verb(c, argc, argv, filev, a)) return;
    remote_req q; shell_call(argc, argv, &q);
    a->rc = q.rc; strcpy(a->text, q.reply); a->blob = q.blob; a->blob_len = q.blob_len;
}

/* ------------------------------------------------------------------ ToastMaster framing (tmx.c) */
/* The Switcher answered a query (STAT, CKGD, RDGD, FMXI ...) with a result and an action with a bare ACK; a 1991
   client may take any result for a query answer, so only these verbs carry text in the ToastMaster framing. */
static int is_query(const char *verb) {
    static const char *q[] = { "STAT", "CKGD", "RDGD", "FMXI", "FSCT", "FSNM", "MEMC", "MEMF", "CKTP", "CKCG", "CKLW", "PJXI", "PJNM", "PJCK", "FSCK", "PJMK", "FSMK", "KEYP", "KEYN",
                               "VERSION", "STATUS", "HELP", "PWD", "DIR", "TYPE", "GET", NULL };
    for (int k = 0; q[k]; k++) if (!_stricmp(verb, q[k])) return 1;
    return 0;
}
static void rexxstatus(conn_t *c, const answer_t *a, int query) {   /* ESC NAK, or ESC [result] ACK */
    c_putc(c, ESC);
    if (a->rc) { c_putc(c, NAK); return; }
    if (query) { if (a->blob) c_write(c, a->blob, (int)a->blob_len); else if (a->text[0]) c_puts(c, a->text); }
    c_putc(c, ACK);
}
static void rexx(conn_t *c, char *text) {                    /* an ARexx call: verb,arg,arg */
    char *argv[REMOTE_MAXARGS]; answer_t a;
    int argc = split_rexx(text, argv, REMOTE_MAXARGS);
    execute(c, argc, argv, 0, &a);                           /* the Switcher had no file verbs: those are host commands */
    rexxstatus(c, &a, argc > 0 && (is_query(argv[0]) || (!_stricmp(argv[0], "IN") && argc == 2) || (!_stricmp(argv[0], "CARD") && argc == 1)));
    free(a.blob);
}
static void toaster_unit(conn_t *c) {                        /* ESC ... GS */
    char buf[BUFLEN]; int n = 0;
    c->tm = 1;
    while (n < BUFLEN - 1) {
        int ch = c_getc(c);
        if (ch < 0) return;
        if (ch == GS) break;
        if (ch) buf[n++] = (char)ch;
    }
    buf[n] = 0;
    if (n) rexx(c, buf);
}
/* get: the file's bytes, then FS LF; "can't open" after a lone FS when it is missing. CAN from the far end stops it. */
static void tm_get(conn_t *c, const char *name) {
    char full[MAX_PATH]; size_t n = 0; char *data = NULL;
    if (!resolve(c, name, full) && is_file(full)) data = read_file(full, &n);
    else { remote_req q; char *av[2] = { "@GET", (char *)name }; shell_call(2, av, &q); if (!q.rc) { data = (char *)q.blob; n = q.blob_len; } }
    if (!data) { c_putc(c, FS); c_puts(c, "\ncan't open "); c_puts(c, name); c_putc(c, '\n'); return; }
    for (size_t k = 0; k < n; k += 1024) {
        size_t m = n - k < 1024 ? n - k : 1024;
        if (c_write(c, data + k, (int)m)) break;
        if (c_pending(c)) { int ch = c_getc(c); if (ch == CAN) break; if (ch == ESC) toaster_unit(c); else if (ch == SUB) command_unit(c); }
    }
    free(data);
    c_putc(c, FS); c_putc(c, '\n');
}
static void tm_put(conn_t *c, const char *arg) {
    char name[64], full[MAX_PATH]; long size = -1; answer_t a;
    { const char *sp = strchr(arg, ' '); if (sp && isdigit((unsigned char)sp[1])) { size = atol(sp + 1); _snprintf(name, sizeof name, "%.*s", (int)(sp - arg), arg); } else _snprintf(name, sizeof name, "%.63s", arg); }
    if (resolve(c, name, full) || is_dir(full) || !writable(full)) { c_puts(c, "\ncan't open "); c_puts(c, name); c_putc(c, '\n'); return; }
    { char parent[MAX_PATH]; strcpy(parent, full); char *sl = strrchr(parent, '\\'); if (sl) { *sl = 0; CreateDirectoryA(parent, NULL); } }
    if (receive_file(c, full, size, size >= 0)) return;
    memset(&a, 0, sizeof a); after_put(full, &a);
    c_putc(c, '\n');
}
/* dos: no command is ever executed. A few are answered in kind, the rest as AmigaDOS would refuse them. Output ends FS LF, as tmx.c's dos() -> get() did. */
static void tm_dos(conn_t *c, char *cmd) {
    char *argv[4]; int argc = split_plain(cmd, argv, 4); char full[MAX_PATH];
    if (argc && (!_stricmp(argv[0], "dir") || !_stricmp(argv[0], "list"))) {
        if (!resolve(c, argc > 1 ? argv[1] : ".", full) && is_dir(full)) { size_t n; char *t = list_dir(full, &n); c_write(c, t, (int)n); free(t); }
        else c_puts(c, "Can't find directory\n");
    } else if (argc && !_stricmp(argv[0], "type") && argc > 1) {
        if (!resolve(c, argv[1], full) && is_file(full)) { size_t n; char *t = read_file(full, &n); if (t) { c_write(c, t, (int)n); free(t); } }
        else c_puts(c, "Can't open file\n");
    } else if (argc && !_stricmp(argv[0], "version")) c_puts(c, "NT-Toaster remote (ToastMaster protocol 1991)\n");
    else if (argc && !_stricmp(argv[0], "execute") && argc > 1 && !_stricmp(argv[1], "cc")) c_puts(c, "cc: nothing to compile here\n");
    else if (argc && !_stricmp(argv[0], "cd")) c_puts(c, "\n");
    else if (argc) { c_puts(c, "Unknown command "); c_puts(c, argv[0]); c_putc(c, '\n'); }
    c_putc(c, FS); c_putc(c, '\n');
}
/* tmx.c's parse(): tokens separated by newline, blank, tab or semicolon; a command takes the rest of its line
   (to a semicolon outside quotes) as its argument; quotes become blanks; comment tokens nest. */
static int tm_parse(conn_t *c, char *s) {
    char *token, *arg; int quote;
    while (*s) {
        while (*s == '\n' || *s == '\r' || *s == ' ' || *s == '\t' || *s == ';') s++;
        token = s;
        while (*s && *s != '\n' && *s != '\r' && *s != ' ' && *s != '\t' && *s != ';') s++;
        arg = s;
        if (*s == '\n' || *s == '\r' || *s == ';') *s++ = 0;
        else if (*s) {
            *s++ = 0;
            while (*s == ' ' || *s == '\t') s++;
            arg = s; quote = 0;
            while (*s && *s != '\n' && *s != '\r' && (quote || *s != ';')) { if (*s == '"') { *s = ' '; quote ^= 1; } s++; }
            if (*s) *s++ = 0;
        }
        if (!*token) continue;
        if (!strcmp(token, "*/")) { if (c->comment) c->comment--; continue; }
        if (c->comment) continue;
        if (!strcmp(token, "/*")) { c->comment++; continue; }
        if (!_stricmp(token, "sw")) rexx(c, arg);
        else if (!_stricmp(token, "put")) tm_put(c, arg);
        else if (!_stricmp(token, "get")) tm_get(c, arg);
        else if (!_stricmp(token, "cd")) { char full[MAX_PATH]; if (!*arg) c->cwd[0] = 0; else if (!resolve(c, arg, full) && is_dir(full)) strcpy(c->cwd, relative(full)); }
        else if (!_stricmp(token, "dos")) tm_dos(c, arg);
        else if (!_stricmp(token, "pwd")) { c_puts(c, "\\"); c_puts(c, c->cwd); c_putc(c, '\n'); }
        else if (!_stricmp(token, "dir")) { char d[] = "dir"; tm_dos(c, d); }
        else if (!_stricmp(token, "cc")) { char d[] = "execute cc"; tm_dos(c, d); }
        else if (!_stricmp(token, "delete")) { char full[MAX_PATH]; if (!resolve(c, arg, full) && is_file(full) && writable(full)) DeleteFileA(full); }
        else if (!_stricmp(token, "beep")) c_putc(c, BEL);
        else if (!_stricmp(token, "done")) return 1;                /* tmx.c quit: we drop the connection */
        else if (!_stricmp(token, "restart")) { c->cwd[0] = 0; c->comment = 0; }
        else if (!_stricmp(token, "switcher")) { c_putc(c, FS); c_putc(c, '\n'); }    /* the Switcher is already running */
        InterlockedIncrement(&g_count);
    }
    return 0;
}
static void command_unit(conn_t *c) {                        /* SUB ... EM */
    char buf[BUFLEN]; int n = 0;
    c->tm = 1;
    while (n < BUFLEN - 1) {
        int ch = c_getc(c);
        if (ch < 0) return;
        if (ch == EM) break;
        if (ch) buf[n++] = (char)ch;
    }
    buf[n] = 0;
    if (n && tm_parse(c, buf)) c->done = 1;
}

/* ------------------------------------------------------------------ plain lines */
static void plain_reply(conn_t *c, const answer_t *a) {
    char head[64];
    if (a->rc) { c_puts(c, "ERR "); c_puts(c, a->text[0] ? a->text : "failed"); c_puts(c, "\r\n"); return; }
    if (a->blob) { _snprintf(head, sizeof head, "OK %llu\r\n", (unsigned long long)a->blob_len); c_puts(c, head); c_write(c, a->blob, (int)a->blob_len); return; }
    c_puts(c, "OK"); if (a->text[0]) { c_putc(c, ' '); c_puts(c, a->text); } c_puts(c, "\r\n");
}
static int plain_line(conn_t *c, int first) {                /* returns 0 to go on, 1 to close */
    char line[LINEMAX]; int n = 0; char *argv[REMOTE_MAXARGS]; answer_t a;
    line[n++] = (char)first;
    for (;;) {
        int ch = c_getc(c);
        if (ch < 0) return 1;
        if (ch == '\n') break;
        if (ch == '\r' || ch == 0) continue;
        if (ch == 8 || ch == 127) { if (n) n--; continue; }       /* a human on telnet */
        if (n < LINEMAX - 1) line[n++] = (char)ch;
    }
    line[n] = 0;
    int argc = split_plain(line, argv, REMOTE_MAXARGS);
    if (!argc) return 0;
    if (!_stricmp(argv[0], "QUIT") && argc == 1 && !c->tm) { c_puts(c, "OK bye\r\n"); return 1; }   /* plain QUIT closes the connection, never the switcher */
    if (!_stricmp(argv[0], "BYE") || !_stricmp(argv[0], "EXIT")) { c_puts(c, "OK bye\r\n"); return 1; }
    execute(c, argc, argv, 1, &a);
    plain_reply(c, &a);
    free(a.blob);
    return 0;
}

/* ------------------------------------------------------------------ a connection */
static void serve(conn_t *c) {
    c_puts(c, "ToastMaster> ");                              /* tmx.c's banner; harmless to a line client, expected by a 1991 one */
    for (;;) {
        int ch = c_getc(c);
        if (ch < 0 || g_stop) break;
        if (ch == ESC) toaster_unit(c);
        else if (ch == SUB) { command_unit(c); if (c->done) break; c_puts(c, "ToastMaster> "); }
        else if (ch == '\r' || ch == '\n' || ch == ' ' || ch == '\t' || ch == 0) continue;
        else if (ch >= 32 && ch < 127) { if (plain_line(c, ch)) break; }
    }
}
static DWORD WINAPI client_thread(LPVOID arg) {
    conn_t *c = (conn_t *)arg;
    InterlockedIncrement(&g_clients);
    serve(c);
    if (c->s != INVALID_SOCKET) { shutdown(c->s, SD_BOTH); closesocket(c->s); }
    InterlockedDecrement(&g_clients);
    free(c);
    return 0;
}
static DWORD WINAPI listen_thread(LPVOID arg) {
    (void)arg;
    while (!g_stop) {
        struct sockaddr_in a; int alen = sizeof a;
        SOCKET s = accept(g_listener, (struct sockaddr *)&a, &alen);
        if (s == INVALID_SOCKET) { if (g_stop) break; Sleep(100); continue; }
        if (g_clients >= MAXCLIENTS) { closesocket(s); continue; }
        SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
        conn_t *c = (conn_t *)calloc(1, sizeof *c);
        c->s = s; c->h = INVALID_HANDLE_VALUE;
        _snprintf(c->peer, sizeof c->peer, "%s:%d", inet_ntoa(a.sin_addr), ntohs(a.sin_port));
        HANDLE t = CreateThread(NULL, 0, client_thread, c, 0, NULL);
        if (t) CloseHandle(t); else { closesocket(s); free(c); }
    }
    return 0;
}
/* The serial port: opened (and reopened after a failure) with the 1991 settings unless the config gives a baud rate. */
static DWORD WINAPI com_thread(LPVOID arg) {
    (void)arg;
    char name[64]; int baud = 9600;
    { strcpy(name, g_com); char *cm = strchr(name, ','); if (cm) { *cm = 0; baud = atoi(cm + 1); if (baud <= 0) baud = 9600; } }
    char dev[80]; _snprintf(dev, sizeof dev, "\\\\.\\%s", name);
    while (!g_stop) {
        HANDLE h = CreateFileA(dev, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) { Sleep(3000); continue; }
        DCB dcb; memset(&dcb, 0, sizeof dcb); dcb.DCBlength = sizeof dcb;
        GetCommState(h, &dcb);
        dcb.BaudRate = (DWORD)baud; dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT;
        dcb.fOutX = dcb.fInX = TRUE; dcb.XonChar = 0x11; dcb.XoffChar = 0x13;   /* XON/XOFF, as ToastMaster's design notes ask */
        dcb.fBinary = TRUE; dcb.fDtrControl = DTR_CONTROL_ENABLE; dcb.fRtsControl = RTS_CONTROL_ENABLE;
        SetCommState(h, &dcb);
        COMMTIMEOUTS to = { MAXDWORD, 0, 500, 0, 2000 }; SetCommTimeouts(h, &to);   /* a read returns what is there, or nothing after 0.5 s */
        conn_t *c = (conn_t *)calloc(1, sizeof *c);
        c->s = INVALID_SOCKET; c->h = h; strcpy(c->peer, name);
        InterlockedIncrement(&g_clients);
        serve(c);
        InterlockedDecrement(&g_clients);
        CloseHandle(h); free(c);
        Sleep(500);
    }
    return 0;
}

/* ------------------------------------------------------------------ start / stop */
int remote_start(HWND hwnd, const char *addr, int port, const char *com, const char *root) {
    int started = 0; char full[MAX_PATH];
    g_hwnd = hwnd; g_stop = 0; g_desc[0] = 0;
    if (!GetFullPathNameA(root, MAX_PATH, full, NULL)) strcpy(full, root);
    { size_t n = strlen(full); while (n > 3 && full[n - 1] == '\\') full[--n] = 0; }
    strcpy(g_root, full);
    for (int k = 0; WRITABLE[k]; k++) { char d[MAX_PATH]; _snprintf(d, sizeof d, "%s\\%s", g_root, WRITABLE[k]); CreateDirectoryA(d, NULL); }
    if (port > 0) {
        SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((u_short)port);
        a.sin_addr.s_addr = (addr && addr[0]) ? inet_addr(addr) : htonl(INADDR_LOOPBACK);
        if (a.sin_addr.s_addr == INADDR_NONE) a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (ls != INVALID_SOCKET) {
            BOOL yes = TRUE; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof yes);
            SetHandleInformation((HANDLE)ls, HANDLE_FLAG_INHERIT, 0);
            if (bind(ls, (struct sockaddr *)&a, sizeof a) == 0 && listen(ls, 4) == 0) {
                g_listener = ls;
                HANDLE t = CreateThread(NULL, 0, listen_thread, NULL, 0, NULL); if (t) CloseHandle(t);
                _snprintf(g_desc, sizeof g_desc, "%s:%d", inet_ntoa(a.sin_addr), port); started++;
            } else closesocket(ls);
        }
    }
    if (com && com[0]) {
        strncpy(g_com, com, sizeof g_com - 1);
        HANDLE t = CreateThread(NULL, 0, com_thread, NULL, 0, NULL); if (t) CloseHandle(t);
        { size_t n = strlen(g_desc); _snprintf(g_desc + n, sizeof g_desc - n, "%s%s", n ? ", " : "", com); }
        started++;
    }
    return started;
}
void remote_stop(void) {
    g_stop = 1;
    if (g_listener != INVALID_SOCKET) { closesocket(g_listener); g_listener = INVALID_SOCKET; }
}
const char *remote_describe(void) { return g_desc; }
int remote_clients(void) { return (int)g_clients; }
unsigned remote_commands(void) { return (unsigned)g_count; }
