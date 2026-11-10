# NT-Toaster — design notes (draft 1, 2026-11-09)

NT-Toaster is a native Windows program that behaves like a NewTek Video Toaster: the real
Switcher panel, four inputs fed by modern video, two outputs, and the original wipes and
effects played from their original files. It is built around a **C card model** that can also
be dropped into WinUAE as a video-slot card, and the same core can drive an **OBS plugin**.

The Copperline Toaster fork (`Video-toaster-flyer-main`) is the oracle: everything NT-Toaster
renders is checked against what the real Switcher software produces on the emulated card.

## 1. What the card actually is (verified)

The Toaster is a composite-video switcher whose only control path is the Amiga's video output.
Per field the Amiga shows a hidden hi-res screen; the card latches the four digital colour lines
of every pixel. Sprite 0 at a fixed horizontal position carries a **line header** on every line:

* **Extended line headers** (EH0–EH7, EH60–6F): 16-bit R/G/B/I words that set latched registers —
  the PV/AM/BM/LK/IS muxes (inputs 1–4, DAC0/1 = framestore banks, ENCODER = Amiga/matte,
  MAIN/MONO), fader value CD and mode CDS (flat, luma key, Amiga-keyed modes), matte colour
  (MA/MB/MP, snow), bank select OBR, live flags ABSE/CERB/BRIDGE/LINP/LINR/AFP/AFR/WERB,
  LUT mode, PED/GAIN, terminators.
* **Write lines** (R=$F000, G bit15): the pixel nibbles of the line are a framestore row
  (nibble = 4 lines per pixel; four passes NH/NL/CH/CL per stored line; zipper second pass
  offset 16 samples; 736 samples on the 1990 card, 768 on the 4000).
* **Read-request lines**: the card answers over the parallel port with framestore bytes
  (quad label + pixel select + complemented copy).
* **DVE lines** (LINP=0): header L gives the framestore line to show on this output line;
  with Quad/TransQuad modes the pixel quad codes say where the warped picture shows over the
  background (the digital effects are per-line address maps + a per-quad key).
* **Latch wipes**: on the 1990 card the R line latches and G/B/I code the source per pixel
  (0=Vid0, 1=Vid1, 6=matte...); DIBGR soft wipes use 4 lines as a 16-level mix per pixel.
* **Framestores**: two banks of 8-bit composite samples (4 fsc, SMPTE 244M levels, 752×480
  stored as normal + complemented copies). Grabs digitise the IS mux; with ABSE the 4000 card
  alternates banks every colour frame. Reads come from bank !OBR, writes go to bank OBR.
* **Outputs**: Program = fader(AM, BM) with the key map; Preview = PV mux.

Everything above is implemented in the fork's `src/toaster/{mod,video,dve,regs,composite}.rs`
(~5,100 lines of Rust incl. media), and was verified this session to within one code unit for
framestore load/save/grab on both cards with Toaster 2.0, 3.1 and Switcher 4.06, and visually
for wipes, DVEs, overlay animations and keys.

## 2. Architecture

```
 +------------------------------------------------------------------+
 |  NT-Toaster shell (Win32/Direct3D or SDL; C/C++)                 |
 |  4 input tiles | Switcher panel | Program / Preview tiles        |
 |  drag-drop files/folders, card selector, effect bank loader      |
 +------------------+-----------------------------+-----------------+
                    |                             |
          +---------v---------+         +---------v---------+
          |  Effect engine    |         |  Video I/O        |
          |  (native player   |         |  ffmpeg decode,   |
          |  of 2.0/3.x/4.x   |         |  capture devices, |
          |  effect files)    |         |  NDI/Decklink/    |
          +---------+---------+         |  virtual cam out  |
                    | "Amiga field"     +-------------------+
                    | (headers + nibbles per line)
          +---------v---------------------------------------+
          |  libtoastercard (C99)                            |
          |  registers, framestore banks, muxes, fader, key, |
          |  DVE warp, composite encode/decode, LUT          |
          |  in: field commands + input pictures             |
          |  out: Program, Preview pictures; port bytes      |
          +--------------------------------------------------+
```

### 2.1 libtoastercard (the C card model)

A straight port of the fork's model with a stable C API:

```c
typedef struct tc_card tc_card;
tc_card* tc_create(tc_generation gen /* TC_ORIGINAL, TC_4000 */);
void     tc_set_input(tc_card*, int n, const tc_picture* rgb);   /* inputs 1-4, 752x480 RGB */
/* One field of Amiga output, as the card sees it: per line a 16-word sprite header and
   768 (or 736) 4-bit samples. The engine fills this; the emulator can dump it for tests. */
void     tc_field(tc_card*, const tc_field_cmds* f, tc_picture* program, tc_picture* preview);
uint8_t  tc_port_byte(tc_card*, int line, int hpos);              /* read-request answers */
void     tc_bank_read(tc_card*, int bank, uint8_t* samples);      /* for FMSV, tests */
```

Design rules:
* No allocation in the per-field path; fixed buffers for two banks, decoded pictures, key map.
* Composite encode/decode exactly as the fork (verified against real framestores).
* Card generation is a constructor parameter (wiring of the four lines, 736/768 samples,
  record-bank rule, ABSE alternation, latch-code table). No per-program branches.
* Test harness: replay Copperline field traces → compare banks and outputs bit-for-bit.
  Done in the fork (2026-11-09): `COPPERLINE_DIAG_TOASTER_TRACE=path` (+ `_FROM`/`_TO` fields)
  writes a gzip stream: per line its header words and 768 RGBA pixels, every ELH latched, and
  per frame the CRC-32 of Program, Preview and the four bank copies. `libtoastercard/tests/replay.py`
  feeds it to the C card through `toastercard.dll`.

### 2.2 Effect engine (native)

Plays the original effect files by generating the same per-field card commands the Switcher
would. Three format generations:

| Generation | Files | Status |
|---|---|---|
| 2.0 (1990 card) | FastGadget hunk modules: 128 algorithmic (param tables → ~a dozen effects.library routines), 94 AFX anims (incl. 4-plane soft wipes), DVE "TRJ" trajectories | AFX format fully decoded + encoder exists (`tools/effects`); algorithmic routines and the sequencer (S/M/F frame counts, T-bar mapping, zipper writes) still to reimplement from `Switcher.main` |
| 3.x (4000 card) | `.aa` modules, same lineage ("Can not load an old version Effect" in 3.1) | not yet decoded |
| 4.x | IFF croutons (CrUD + ANIM/ALGO/DVE/CRFX data) | decoded independently by Video Toaster Reborn (C++); reuse as reference, do not copy (no licence) |

The engine's output is **not RGB**: it is the Amiga field (headers + nibbles) that libtoastercard
consumes. That keeps the card model as the single place where video is made, and makes the
engine testable by comparing its field commands against Copperline traces of the same effect.

Order of work: 2.0 anims (already playable) → 2.0 latch/soft wipes → 2.0 DVE trajectories →
2.0 algorithmic family → sequencer/T-bar → 3.x → 4.x.

### 2.3 Shell

* Panel: the Switcher panel bitmaps/fonts come from the Switcher's own data (2.0 panel in
  `Switcher.main`, 3.x/4.x in the Programs tree); buttons map to the ARexx-equivalent actions
  (TAKE, AUTO, GRID, S/M/F, M00n/P00n/MDVn/PDVn, FREZ, FMLD/FMSV).
* Inputs: ffmpeg decode of files/folders (playlist per input), capture devices (dshow), SRT/NDI
  URLs; each tile shows its source; stills letterboxed to 4:3 as the emulator does.
* Outputs: Program and Preview tiles; outputs via NDI SDK, Decklink SDK, virtual camera, or an
  ffmpeg pipe (UDP/SRT/RTMP) as the fork does today.
* Framestore drawers: read/write the real `.FS` ILBM format (2.0/4000) so files round-trip
  with the emulator and real machines.

### 2.4 OBS plugin

`obs-toaster`: a transition plugin (two sources + progress → card model + effect engine) plus a
source plugin for the full switcher if wanted. OBS supplies inputs, NDI, Decklink, streaming.

### 2.5 WinUAE card

`libtoastercard` wrapped as a WinUAE video-slot device: hook the Denise/Lisa digital output
per line (4 lines per pixel from the colour value), parse headers exactly as the fork does,
answer CIA-A parallel reads, drive the Flyer-less card. The fork's `docs/toaster/toaster-protocol.md`
and `video-path-spec.md` are the specification; this is the same hook Copperline uses.

## 3. Oracle and tests

* Golden runs: Copperline + real Switcher (2.0 on the 1990 card; 3.1/4.06 on the 4000) driven
  by ARexx (`vt20drive.py`, `vt31drive.py`, `vt42drive.py`) with Program captures.
* Field traces from the fork (to add) replayed into libtoastercard: bit-exact banks/outputs.
* Effect-by-effect comparison: engine-generated field commands vs trace; rendered Program vs
  captures (MAD/PSNR, contact sheets) — same method as the Reborn comparison (`cmp_reborn.py`).
* Framestore round trips with John's decoder (`fsrawcompare.py`): luma/chroma to a code unit.

## 4. Milestones

1. **Trace dump in the fork** + **libtoastercard** passing bit-exact replay of 2.0 and 3.1 runs.
2. **2.0 effect player**: all 222 shipped effects match the emulator (anims first, then wipes,
   DVEs, algorithmic).
3. **Shell alpha**: 4 inputs, panel, 2 outputs, 1990 card, effect bank loading, NDI out.
4. **OBS transition plugin** on the same core.
5. **4000 generations** (3.x, 4.x effects) and **WinUAE card**.

## 5. Open questions

* Panel rendering: reuse the Switcher's own panel data (pixel-exact, needs the binaries) vs a
  redrawn panel (redistributable). Probably both: exact when the user's Toaster files exist.
* Sound: the 1990 card has none; 4.x anim croutons carry sound; the fork streams
  switcher-following audio. Decide per output.
* Licensing: NewTek released the 4.x sources in 2004 (Open Video Toaster); 2.0/3.x binaries are
  John's own installs. NT-Toaster ships no NewTek files; users point it at theirs.
