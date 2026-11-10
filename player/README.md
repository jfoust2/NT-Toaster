# NT-Toaster effect player (milestone 2) — notes

Prototype in Python (`fxplay.py`) that generates the Amiga fields the Toaster 2.0 Switcher sends
for an AFX effect and drives `libtoastercard` with them. Verified against Copperline traces of the
real Switcher (`C:/claude/toaster/work/traces/t20-*.tctr.gz`); the C port follows once the field
programs of all effect families are known.

Tools: `fxplay.py EFFECT --trace T.gz --t0 FIELD [--muxes AM,BM,PV]` (plays and compares line
codes + Program/Preview CRCs), `fxsched.py TRACE` (finds the header bursts = effect starts/ends),
scratchpad `fxtrace.py` (per-field header/line summary + code images) and `fxmatch.py` (matches
trace field images to AFX frames: schedule and geometry).

## What the Switcher 2.0 actually sends for an AFX wipe (learnt from Forty, 2026-11-09)

A field is 285 lines, vpos 20..304. Lines 21..261 are the 241 picture lines (bitmap row = vpos-21);
line 20 and 262..304 carry all-zero headers and background. The sprite header occupies card
pixels 4..35 (16 lo-res pixel pairs, bits 15..0); only bits 15..8 are sprite data, bits 7..0 are
the bitmap underneath, so the low byte of every header word is noise. The bitmap starts at card
pixel 12 (hires 736 wide → 1:1; lores 384 → 2 card px per pixel; superhires 1472 → every other).
Pixels 0..3 show bitmap columns -12..-9, i.e. the previous row's pixels 724..727 from memory.

The wipe is a **DIBGR per-pixel mix**, not a latch: the fader (CDS=4) takes each pixel's four-line
code (0..15) from the Amiga picture as the mix between the AM bus (Program) and the BM bus
(Preview), with CD = $FF. Palette entry → code: R nibble ≥8 → R line, G ≥8 → G, B ≥8 → B, B odd →
I (`$776` = 0, `$889` = 15, `$878` = 5, `$787` = 10, 16-colour soft palettes = 0..15).

Field program, t0 = the field of the first header burst, n frames, h = fields per frame:

| field | lines 21-26 | other picture lines | bitmap | notes |
|---|---|---|---|---|
| t0 | burst 1: EH0 8F00/7400, EH4 9F00/FF00/1400 (CDS Dibgr, CD FF), EH2 A000+AM<<8 / F000 / 2100+BM<<8, EH1 4C00 / F000+PV<<8 / 3800, EH6 B000/F800/4800, EH0 8F00/7500/5100 | address headers F000/7000/((row&15)<<12)/((row>>4)<<12) | leftover panel | |
| t0+1, t0+2 | F000/7000/0000/0000 | same | frame 0 (blank) | |
| t0+2+h·k .. +h-1 | F000/7000/0000/0000 | same | frame k, k = 1..n-3 | |
| t0+2+h·(n-2) | burst 2 (EH4 CDS=Cd) | address headers | cleared | colour 0 = last palette entry from here on; marker write line at vpos 20 |
| next 8 fields | F000/7000/0000/0000 | | cleared (all colour 0 = fill) | marker write lines (header FFFF×4, all fill colour) at vpos 20 every field, vpos 262 on odd fields |
| burst 2 + 9 | burst 3: AM←BM, PV←AM (buses swapped), CDS=Cd | address headers | panel returns | end |

**Speeds** (`STAT SPED`): S = -1 → h = 3, M = 0 → h = 2, F = 1 → h = 1. `GRID` resets the speed to the effect's
default (F for the effects tried), so a speed set before the grid selection is lost. The Switcher also
stalls when it cannot decode a frame within a field (VanGogh: one field at the start; Soft40: seven
frames held twice in the middle; Pour: two fields per frame throughout); the player plays the nominal rate.

Results (Program and Preview CRC-identical to the emulator in every frame): Forty at F (35 frames),
S (92) and M (lines exact), Spiral40 (41; 72 frames), Shatter (38; 384×241 lores, 1 plane),
BlocksSmall (26; 2 planes, codes 0/5/10/15). Lines code-exact to 99.9% (the rest: the row-240
address word, and frames 32-39 of Forty where the AFX decoder differs from the Switcher by a few pixels).
Lores effects: 384 px → 2 card px each, 368 visible; the border pixels 0..3 come from the previous
row's lores pixels 378,378,379,379 (superhires: 1448,1450,1452,1454).

**Overlay anims** (`latch=0` palettes such as ClapBoard `000 777 fff 0ff`): BM = 7 with its WIPE bit
(latch mode), CDS = Cd, CD = FF; palette entries become latch codes: R line = latch, G/B/I = source
(1 = the current Program input, 0 = the other input, 6 = matte), and EH3 (matte colour) changes
between frames (one colour at a time). The index→source/colour mapping still has to be worked out.

**Trajectory DVEs** (TRJ, "Take off, eh?" etc., the small `New.*`/`TDE.*` files): burst with BM = DAC0
(or DAC1), IS = the Preview input, CDS = Quaf, LINP = 0; every picture line then carries the CERB
record flag (G bit 15; the card digitises the IS input live into the bank) and the framestore line
address in B/I, and the pixels carry two-bit quad codes (0/4/8/12) = the DVE quad labels. The
geometry per field comes from the Switcher's trajectory routines (to derive or to record).


Open: superhires geometry (Cube6-type effects use framestore writes with ABSE: a different program),
overlay anims (index → source/matte mapping), the DVE trajectories and the algorithmic effects
(derive the geometry or record field scripts from the oracle), then the C port.

## Field scripts: playing every effect exactly (2026-11-09)

Rather than re-deriving each effect family's generator, the complete route is to record what the
real Switcher sends. `fxs.py` defines the **FXS2 field script**: per field, every line's four
header words and its 768 card codes (run-length coded, zlib), plus metadata. Playback regenerates
the pixels from the codes with canonical colours and rewrites the video-input mux nibbles of the
header bursts for the buses in use. A script has a *select* part (the header bursts the Switcher
sends when the effect is selected; may be empty) and a *run* part (from 3 fields before AUTO to 10
after it returns).

Capture pipeline (original card, Toaster 2.0):
* `fxbatch.py PAGE SPEED` boots the oracle and, for each of the page's 32 cells: resets the buses to
  Main = input 1 / Preview = input 2 (a canonical state; after a trajectory "On" the Switcher leaves
  Program on DV1 and the next selection would then send a different preparatory burst), selects the
  cell, reads its name, sets the speed, AUTO. Times are logged with `time('E')` to 1/100 s, with an
  M002 calibration marker.
* `fxsplit.py NAME` streams the trace once, maps log times to fields through the marker, cuts one
  script per effect into `scripts/2.0/`, and verifies: each script alone on a fresh card, and the
  whole captured window in sequence on one card against the emulator's output CRCs.

Page A at F: 32 scripts (TRJ/TMB trajectories, the 40th-party wipes, ClapBoard, Sine Matte, Shatter,
PeelFlyAway, Cube, the Blocks, Van Gogh, Spray Paint, Pour, Drip, Smooth Fade), **every effect
frame-exact in sequence** (Program and Preview). Getting there fixed two C-card details: the snow
generator's seed and the matte hue's radians expression now equal the fork's.

Notes for the shell: start every effect from a canonical state (after a DVE the Program bus sits on a
live-digitising DAC; cut to the live input first); play the select part when an effect is chosen and
the run part on AUTO; the T-bar can index the slow script's run part.

**Native playback** (2026-11-09): `../libtoastercard/tc_fx.c` plays these scripts in C;
`../tools/fxrender.c` strings scripts together the way a switcher would (select, run, swap buses, cut to
the live input) and writes Program frames: about 1190 fields/s on one core, 20x real time.
`C:/claude/toaster/demo/native-fx-pageA.mp4` shows fourteen page-A effects rendered that way.
Open: PeelFlyAway and Cube show black behind the flying picture (background quads are $FE, the
framestore's blank area in both card models) — to confirm against memory of the real machine; cell F34
"Old Film" does not return from AUTO and is skipped by the batch.

## Toaster 3.1 effects (4000 card), added 2026-11-09

The 2.0 library is complete: 191 effects at S, M and F in `scripts/2.0`, all frame-exact in sequence.
(The "select part" described above turned out to be a mistake and is empty in all current scripts.)

The 4000 card needed its own format and its own capture method.

**FXS3** (`fxs3.py`, `../libtoastercard/tc_fx.c`): `'FXS3' | u8 gen | u8 run format | u16 nfields |
u16 metalen | meta JSON | zlib(...)` with the FXS2 field/line layout. Run format 1 stores a run as
`(u16 count, u32 RGBA)`: the slot pixel itself, because the 4000 card reads different colour bits per
block and its effects put colour graphics on the video. A line whose `nruns` is `0xFFFF` / `0xFFFE`
has the same pixels as that line one / two fields earlier. The C player loads both formats.

**Capture** (`fxrun31.py PAGE SPEED [--skip-loops]` drives it all):
* `fxbatch31.py` boots the emulated A4000 with Switcher 3.1 and walks the page by ARexx. Per cell:
  reset the buses, GRID, STAT FXNM / SPED / FCNT, speed, a **marker** (Preview to a spare input and
  back), AUTO, then wait the effect's frame count plus 2.5 s. It watches the ARexx log: it stops the
  emulator a few seconds after the script's END line, or after 75 s of silence (a looping effect
  never lets AUTO return), and reports which cells are left.
* `fxsplit31.py NAME` streams the trace through the C card in sequence (checking every frame against
  the emulator's CRCs), finds the markers (a short Preview pulse), and cuts each effect as the
  stretch where the header words change between the AUTO and the next cell's reset. The first reset
  becomes `_cut.fxs`: what the 3.1 Switcher sends for a cut and while idle.
* Why markers: in 3.1 AUTO returns before the effect ends, and the Amiga clock loses time while an
  effect runs (about a second per second of effect), so log times drift against the field count.
* `fxtimeline.py NAME` prints when headers, pixels and outputs change in a trace, with the log's
  events placed on it. `fxremapcheck.py` / `fxremapdiff.py` compare an effect recorded on inputs 1/2
  and rewritten to other buses with the same effect recorded on those inputs.

Reports: `reports/fx31-<page>-<speed>.txt`; cells that hang or were skipped: `reports/fx31-hung.txt`.
Traces (`work/traces/fx31-*.tctr.gz`, about 1-2 GB a page) are kept so a page can be split again.
