# libtoastercard

A C99 model of the NewTek Video Toaster card (original 1990 card and Toaster 4000), ported
module by module from the verified Rust model in the Copperline Toaster fork
(`src/toaster`, GPL-3.0-or-later). The port is GPL-2.0-or-later or GPL-3.0-or-later at your
choice; see Licence at the end.

Status (2026-11-09):

| Module | Port of | Tests | Notes |
|---|---|---|---|
| `tc_composite` | `composite.rs` | unit tests + `tests/framestore_roundtrip.py` against the real `ColorBars` framestore (luma +0.78, chroma corr 0.995, same as the Rust model) | encoder/decoder of the 4 fsc composite sample format |
| `tc_regs` | `regs.rs`, `Header::kind` | unit tests | line-header classification (ELH / write / read / dummy) and the latched registers |
| `tc_framestore` | `FrameStore`, `store_write_line`, `Video::grab`, `framestore_picture` | unit tests | two banks × two copies × 512 lines × 768 samples; zipper writes; grab; decode |
| `tc_lines` | `lines_of` | unit tests | pixel colour → the four card lines, both wirings |
| `tc_card` | `take_field`, `take_line`, `record_input`, `produce_outputs`, `bus_picture`, `fader_key`, `source_picture`, `dac_picture` | smoke tests (dissolve, matte, write → DAC playback) | consumes per-line headers + RGBA pixels, keeps regs/banks, live recording with ABSE alternation, composes Program/Preview for the linear modes: muxes, flat fader, luma key, Amiga key modes (Dib/Dibgr/PixelSw), matte/snow, MONO |
| `tc_dve` | `dve.rs` (line/quad address map, colour quads, QUAF/TRANSQUAD key) | unit tests (identity map, shifted map, colour/black quads, key) | used by `tc_card` for mapped DAC playback and the DVE key modes |
| latch wipes | `latch_codes_into`, `bus_picture` | — (needs a trace) | in `tc_card` (AM/BM = 7 + WIPE: a source per pixel from the Amiga picture) |
| interface overlay | `overlay_interface` (USERON) | — | in `tc_card` (Preview) |

Four-line decode on the 4000 card (from the 4.2 switcher's cop.a / copchip.a palette comments,
2026-11-09): the AA palettes set each card line through two alternative low colour bits, and the
card's blocks are wired to different ones. `tc_lines_dve_of` (DVE playfield quad labels: I=G0,
B=R0, G=G1, R=R1), `tc_lines_key_of` (interface planes: keys, latch wipes, overlay: I=B1, B=B0,
G=G1, R=R1), `tc_lines_of` (sprite headers and framestore write data, which set both bits: the
union). The fork's original per-context decodes match this; a short-lived "union everywhere"
patch (reverted) made panel pixels bleed into 4.06's digital effects.

Power-on state: `tc_regs_init` loads the fork's `ELH_DEFAULTS` (the switcher's VTSetUp values:
WERB + LINP + matte set, muxes on Vid0, CD = $FF), which matters for the first write line the
switcher sends before its first EH0.

Verified 2026-11-09 against Copperline field traces (`C:/claude/toaster/work/traces/`):
* Toaster 3.1 from power-on through the switcher's start-up, with a moving video on input 1 and
  the trace's input-picture records: banks **and** both outputs CRC-exact in all 614 frames
  (`t31-live.tctr.gz`). The harness settles pending grabs before ending a field and reads the banks
  unsettled after it, the order the emulator uses when it takes its CRCs (`tc_card_settle`,
  `tc_card_banks_raw`).
* Toaster 3.1 from power-on, live video on input 1, then both outputs on framestores through two
  FMLDs, TAKE and the "Take off, eh?" DVE wipe (`t31-fsonly2.tctr.gz`, recorded with the fork's
  per-context decodes restored): banks and both outputs CRC-exact in all 1324 frames.
* **Original 1990 card**, Toaster 2.0 from power-on through a wipe, a framestore load (FMLD 53), a
  TAKE and a second wipe, stills on the inputs (`t20-full.tctr.gz`, replayed with `--gen original`
  because the fork of the day wrote the trace header's generation flag before the config selected
  the card; since 2026-11-12 the header is written with the first record and carries the right
  flag, and a fresh power-on trace of the same software, `t20-hdr0.tctr.gz`, replays without the
  override: 710 frames CRC-exact): banks and both outputs CRC-exact in all 1351 frames.
* Switcher 4.06 from power-on through the "Blinds 3 Expand" ALGO DVE (`t42-blinds-full.tctr.gz`):
  banks and both outputs CRC-exact in all 2069 frames, the 15 DVE frames included. The same
  frames match Video Toaster Reborn's native render of the crouton visually frame by frame
  (`cmp_trace_reborn.py`; mean difference 6-7 levels after fitting a 4-pixel raster offset, the
  rest being how the two tools fit the input stills).

Replay harness: `tests/replay.py TRACE.gz [--inputs DIR] [--verbose] [--dump-frames f1,f2 --dump-dir D]`
feeds a v2 trace into the DLL card and compares bank CRCs every frame and output CRCs where the
sources are known; 'I' records (input pictures, traces from 2026-11-09 on) set the inputs. Note for
ctypes users: `tc_header` is passed by value, so it must be a ctypes Structure, not an array.

Build and test (MSVC):

```
build_tests.bat      # compiles each module with its test and runs them
build_dll.bat        # toastercard.dll for the Python harnesses (ctypes)
```

Oracle: Copperline traces (`COPPERLINE_DIAG_TOASTER_TRACE=path`, added to the fork 2026-11-09)
record, per field, every line header and the line's pixels plus CRCs of the composed outputs and
of the banks after the frame. `tests/replay.py` (to come) feeds a trace into the C card and checks
the CRCs field by field.

## tc_fx: effect field scripts (2026-11-09)

`tc_fx.h/.c` loads an FXS2 field script (recorded from the real Switcher by `../player/fxbatch.py` and
`fxsplit.py`; format in `tc_fx.h`) and plays it a field at a time into a card:
`tc_fx_load_file`, `tc_fx_fields`, `tc_fx_select_fields`, `tc_fx_play_field(fx, k, card, main, preview)`.
It carries its own inflate, so the library still has no dependencies. Playback rewrites the
video-input mux nibbles of EH1/EH2 for the buses in use and, on the original card, the latch source
codes in the pixels while a fader bus is in latch mode. `tests/test_fx.c` (embedded script) and
`tests/fx_crosscheck.py` (C player vs the Python player on real scripts: 1143 frames, 0 differ).

## Licence

libtoastercard is offered under the GNU General Public License, version 2 or later, **or** version 3
or later, at your choice (`COPYING.GPL2` here, `../COPYING` for GPL-3). The source headers say
`SPDX-License-Identifier: GPL-2.0-or-later OR GPL-3.0-or-later`.

The library is a port of the Toaster model in `src/toaster/` of the Copperline Toaster fork, which
is GPL-3.0-or-later. Its author granted the GPL-2 option on 2026-11-15 in
https://github.com/TronMetatron/Video-toaster-flyer/issues/10 :

> Yes. libtoastercard may be distributed under GPL-2.0-or-later as well as GPL-3.0-or-later, so it
> can be built into WinUAE and published as a binary.
>
> This covers the C port of the Toaster card model from src/toaster/ only; this repository itself
> stays GPL-3.0-or-later. Please make sure the port contains nothing taken from Copperline's own code
> outside src/toaster/, since that part isn't mine to relicense.

It contains nothing from outside `src/toaster/`: the modules name what they port in their header
comments (`mod.rs`, `regs.rs`, `composite.rs`, `dve.rs`), and `tc_fsfile` and `tc_fx` are NT-Toaster's
own. The GPL-2 option exists so that the library can be built into WinUAE (GPL-2); the rest of
NT-Toaster (shell, player, tools) stays GPL-3.0-or-later.
