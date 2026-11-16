/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster — remote control port (see remote.c and REMOTE.md).
 *
 * remote.c owns the transports (a TCP listener, a COM port), the two framings (plain lines, and the
 * 1991 ToastMaster serial protocol) and the file sandbox. Every Switcher verb it cannot answer by
 * itself goes to the shell as a remote_req, delivered on the UI thread with SendMessage(WM_REMOTE),
 * so the shell's own panel functions run exactly as a mouse click would run them. */
#ifndef NT_REMOTE_H
#define NT_REMOTE_H
#include <windows.h>
#include <stddef.h>

#define WM_REMOTE (WM_APP + 17)
#define REMOTE_MAXARGS 16

typedef struct remote_req {
    int argc; char *argv[REMOTE_MAXARGS];   /* argv[0] = the verb, upper case; the arguments as sent */
    int rc;                                 /* 0 = OK, 10 = failure (the Switcher's ARexx return codes) */
    char reply[2048];                       /* the result text (a STAT answer, or the reason of a failure) */
    void *blob; size_t blob_len;            /* a binary answer (a picture, a framestore file): malloc'd by the shell, freed by remote.c */
    const char *path;                       /* for the file verbs the shell helps with (@IMPORT): the full path inside the sandbox */
} remote_req;

/* Start listening. `bind` is the address of the TCP listener ("127.0.0.1" normally), `port` 0 = no TCP;
   `com` a serial port such as "COM3" or "COM3,9600" or "" = none; `root` the folder the file commands
   are confined to. Returns the number of transports started (0 = nothing to do or everything failed). */
int remote_start(HWND hwnd, const char *bind, int port, const char *com, const char *root);
void remote_stop(void);
const char *remote_describe(void);          /* "127.0.0.1:2323, COM3" for the status line */
int remote_clients(void);
unsigned remote_commands(void);             /* how many commands have been executed */

/* Provided by the shell: executes one request on the UI thread. */
void shell_remote(remote_req *r);

#endif
