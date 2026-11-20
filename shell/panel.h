/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster panel: the Switcher's screen as a picture, composed from a skin and a state.
 *
 * No window system in here. A panel loads a skin (the NTS1 file the skin tools cut from pictures of the
 * real Switcher: the whole 716x484 screen as a background and every live control lit and unlit), and
 * composes the screen for a given state into any 716x484 buffer of 0xAARRGGBB pixels. It also answers
 * where a point lands (which crouton, bus button, tab, the T-bar, or one of the original Switcher's
 * controls that NT-Toaster leaves inactive), turns a T-bar drag into a position, and resamples the
 * picture to the TV aspect. The Win32 shell and an OBS dock draw the same pixels through this.
 */
#ifndef NT_PANEL_H
#define NT_PANEL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define PANEL_W 716
#define PANEL_H 484
#define PANEL_TV_H 569          /* the screen at the TV aspect: the 752x480 raster fills 4:3, so rows are 1.175 times taller */

/* bus values, as the shell and the card's script player use them */
enum { PANEL_BUS_IN1 = 1, PANEL_BUS_IN2, PANEL_BUS_IN3, PANEL_BUS_IN4, PANEL_BUS_DV1, PANEL_BUS_DV2, PANEL_BUS_BKG };

typedef struct panel_cell {
    char cell[5];                   /* "A11" .. */
    int has_script;                 /* an effect recording exists (else drawn dimmed) */
    int has_icon;                   /* `icon` holds the module's 80x48 RGB picture (used when the skin has no crouton) */
    const unsigned char *icon;
} panel_cell_t;

typedef struct panel_state {
    int gen;                        /* 0: the original card and the Toaster 2.0 screen; 1: the 4000 and the 3.1 screen */
    int page, sel;                  /* grid page; selected cell index (page * 32 + k) or -1 */
    int ncells; const panel_cell_t *cells;
    int main_bus, prev_bus;         /* PANEL_BUS_* */
    int ovl_bus, key_mode;          /* the Overlay bus (0 = none) and the luminance key: 0 off, 1 black, 2 white (2.0 screen) */
    char speed;                     /* 'S', 'M', 'F' */
    int running;                    /* an effect is running: AUTO lit, the handle lit on the 4000 */
    int dragging;                   /* the T-bar is being dragged */
    int frozen;                     /* FREEZE lit */
    double tbar;                    /* the handle's position, 0 at rest to 1 at the end */
    const char *kp_name;            /* 2.0 screen: the keypad box under the tabs, in the Switcher's own faces: this text (NULL: the skin's), */
    int kp_num, kp_clip;            /* its number (0..999), the clip level above the scissors (< 0: the skin's) */
} panel_state_t;

/* what a point of the panel is */
enum { PH_NONE, PH_CELL, PH_TAB, PH_BUSP, PH_BUSV, PH_TAKE, PH_AUTO, PH_SPD, PH_TBAR, PH_DEAD, PH_FREEZE, PH_FSLOAD, PH_FSSAVE, PH_BUSO, PH_KEY, PH_CLIP };
typedef struct panel_hit { int kind, arg; int x, y, w, h; } panel_hit_t;
/* PH_CELL: arg = k on the page (0..31).  PH_TAB: page.  PH_BUSP / PH_BUSV: the bus value.  PH_SPD: 0 S, 1 M, 2 F.
   PH_DEAD: an index for panel_dead(). */

typedef struct panel panel_t;

panel_t *panel_create(void);
void panel_destroy(panel_t *p);
/* Load a skin file (NTS1). Returns the number of pieces, 0 if it could not be read (the panel then draws plain buttons). */
int panel_load_skin(panel_t *p, const char *path);
/* The same from the file's bytes in memory (a host without a file system, such as the web version). */
int panel_load_skin_mem(panel_t *p, const unsigned char *data, size_t len);
int panel_has_skin(const panel_t *p);

/* Compose the screen for `st` into `out` (PANEL_W * PANEL_H pixels, 0xAARRGGBB, row-major). */
void panel_compose(panel_t *p, const panel_state_t *st, uint32_t *out);
/* What is at (x, y) in panel pixels, after the last compose; NULL for nothing. */
const panel_hit_t *panel_hit(const panel_t *p, int x, int y);
/* All the hit areas of the last compose, for a host that gives every dead pixel to the nearest live control. */
int panel_hits(const panel_t *p, const panel_hit_t **hits);
/* The T-bar position for a pointer at panel row `y` (the handle's centre follows the pointer), 0..1. */
double panel_tbar_from_y(int gen, double y);
/* The original Switcher's control that NT-Toaster leaves inactive: its name and what it did. */
const char *panel_dead_name(int gen, int k);
const char *panel_dead_what(int gen, int k);
/* The screen at the TV aspect: PANEL_W x PANEL_TV_H from PANEL_W x PANEL_H, rows blended, columns untouched. */
void panel_resample_tv(const uint32_t *in, uint32_t *out);
/* How many grid pages the cells fill (1..9). */
int panel_pages(int ncells);

#ifdef __cplusplus
}
#endif
#endif
