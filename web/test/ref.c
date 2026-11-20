/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ref — the web engine built natively, driven the way check.py drives the page, printing a hash of every composed
 * Program frame so the two can be compared field for field.
 *
 * Usage: ref SKIN.dat GRID.dat IN1.ppm IN2.ppm CELL SPEED SCRIPT.lzma [IDLE] [--tbar] [--fs1 FILE] [--fs2 FILE]
 *   IN1/IN2        752x480 P6 PPMs on inputs 1 and 2 (Program on 1, Preview on 2)
 *   CELL SPEED     the crouton (A31...) and the speed letter of SCRIPT.lzma (a packed recording from web/dist/scripts)
 *   IDLE           idle fields before the effect (default 10)
 *   --tbar         scrub with the T-bar instead of AUTO: the bar is dragged down a step every field, then released at the bottom
 *   --fs1 / --fs2  Toaster framestore files loaded into DV1 / DV2 first, as the page preloads them
 *
 * Prints "input N HASH", "idle N HASH" and "frame N HASH" lines (FNV-1a over the RGBA bytes), then "panel HASH" and
 * "status: ...". */
#include "../engine/web_engine.c"

static uint8_t *slurp(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)n + 1);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    fclose(f); *len = (size_t)n; return buf;
}
static int load_ppm(const char *path, tc_rgba *pic) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    int w = 0, h = 0, maxv = 0;
    if (fscanf(f, "P6 %d %d %d", &w, &h, &maxv) != 3 || w != PW || h != PH || maxv != 255) { fclose(f); return 0; }
    fgetc(f);
    static uint8_t row[PW * 3];
    for (int y = 0; y < h; y++) { if (fread(row, 3, PW, f) != PW) { fclose(f); return 0; } for (int x = 0; x < w; x++) pic[(size_t)y * w + x] = tc_rgba_make(row[3 * x], row[3 * x + 1], row[3 * x + 2]); }
    fclose(f); return 1;
}
static uint32_t fnv(const uint8_t *p, size_t n) { uint32_t h = 0x811c9dc5u; for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x01000193u; } return h; }
static void frame_line(int *frames) { printf("frame %d %08x\n", (*frames)++, fnv((const uint8_t *)we_program(), NPIX * 4)); }

int main(int argc, char **argv) {
    if (argc < 8) { fprintf(stderr, "usage: ref SKIN.dat GRID.dat IN1.ppm IN2.ppm CELL SPEED SCRIPT.lzma [IDLE] [--tbar] [--fs1 FILE] [--fs2 FILE]\n"); return 2; }
    int idle = 10, tbar = 0; const char *fs[2] = { NULL, NULL };
    for (int i = 8; i < argc; i++) {
        if (!strcmp(argv[i], "--tbar")) tbar = 1;
        else if (!strcmp(argv[i], "--fs1") && i + 1 < argc) fs[0] = argv[++i];
        else if (!strcmp(argv[i], "--fs2") && i + 1 < argc) fs[1] = argv[++i];
        else idle = atoi(argv[i]);
    }
    size_t n; uint8_t *d;
    if (!we_init()) return 1;
    d = slurp(argv[1], &n); if (!d) { fprintf(stderr, "no skin\n"); return 1; } we_load_skin(d, n); free(d);
    d = slurp(argv[2], &n); if (!d) { fprintf(stderr, "no grid\n"); return 1; } we_load_grid(d, n); free(d);
    for (int k = 0; k < g_ncells; k++) if (g_cells[k].file[0]) we_set_cell_info(k, 7, 'M', 0, 0, 0);   /* as the page: every cell with an effect file has its three recordings */
    for (int b = 0; b < 2; b++) if (fs[b]) {
        d = slurp(fs[b], &n); if (!d) { fprintf(stderr, "no framestore %s\n", fs[b]); return 1; }
        const char *nm = strrchr(fs[b], 92); if (!nm) nm = strrchr(fs[b], '/'); nm = nm ? nm + 1 : fs[b];   /* 92: a backslash */
        if (we_fs_load(b, d, n, nm)) { fprintf(stderr, "framestore refused: %s\n", we_status()); return 1; }
        free(d);
    }
    if (!load_ppm(argv[3], g_inpic[0]) || !load_ppm(argv[4], g_inpic[1])) { fprintf(stderr, "need 752x480 P6 PPMs\n"); return 1; }
    int cell = we_cell_index(argv[5]); char sp = argv[6][0];
    if (cell < 0) { fprintf(stderr, "no cell %s\n", argv[5]); return 1; }
    we_set_cell_info(cell, 7, sp, 0, 0, 0);
    for (int i = 0; i < 2; i++) printf("input %d %08x\n", i, fnv((const uint8_t *)g_inpic[i], NPIX * 4));
    we_field();                                   /* the page runs one field when it has loaded */
    we_set_bus(0, 1); we_set_bus(1, 2);           /* and the check sets the buses */
    for (int k = 0; k < idle; k++) if (we_field()) printf("idle %d %08x\n", k, fnv((const uint8_t *)we_program(), NPIX * 4));
    we_select_cell(cell);
    we_set_speed(sp);
    d = slurp(argv[7], &n); if (!d) { fprintf(stderr, "no script\n"); return 1; }
    if (!we_script_loaded(cell, sp, d, n)) { fprintf(stderr, "script refused: %s\n", we_status()); return 1; }
    free(d);
    if (sp != 'S') {                              /* the page also fetches the slow recording for the T-bar; AUTO does not need it, the T-bar check runs at S */
        d = slurp(argv[7], &n);                   /* (the same bytes stand in: a different speed makes no difference to AUTO) */
        free(d); g_want[1].cell = -1;
    }
    int frames = 0, k = 0;
    if (!tbar) {
        we_auto();
        while (we_get(WG_RUNNING) || k < 4) { if (we_field()) frame_line(&frames); if (!we_get(WG_RUNNING)) k++; }
    } else {
        we_tbar_down(320.0);
        for (int step = 0; step <= 100; step++) { we_tbar_move(320.0 + step * 1.3); if (we_field()) frame_line(&frames); }
        we_tbar_move(500.0); we_tbar_up();
        for (int j = 0; j < 6; j++) if (we_field()) frame_line(&frames);
    }
    printf("panel %08x\n", fnv(we_panel(), CROP_W * CROP_H * 4));
    printf("status: %s\n", we_status());
    printf("main %d prev %d fields %d frames %d\n", we_get(WG_MAIN), we_get(WG_PREV), we_get(WG_FIELDS), we_get(WG_FRAMES));
    return 0;
}
