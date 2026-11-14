# NT-Toaster

A NewTek Video Toaster in software: the 1990 card and the Toaster 4000 card as a C model, a
native Windows switcher built on it, the tools that record the original effects from the real
Switcher software running in an emulator, and the pieces that put the card into WinUAE and OBS.

| Part | What it is |
|---|---|
| `libtoastercard/` | The card model in C: composite framestore banks, line headers and latched registers, the four input lines, wipes, digital video effects, Toaster framestore files. A module-by-module port of the Toaster model in the [Copperline Toaster fork](https://github.com/TronMetatron/Video-toaster-flyer), verified CRC-exact against it frame by frame on field traces of Switcher 4.2, 4.06 and Toaster 2.0. Builds as a DLL, a static library, and a test binary (`build_*.bat`). `tests/` holds the C unit tests and the Python trace replay. |
| `shell/` | NT-Toaster, the Windows switcher: four input tiles fed by files, cameras, streams, the desktop or NDI; the Switcher panel; Program and Preview with recording, streaming and NDI out. One C file, Win32/GDI, ffmpeg for decoding and encoding. |
| `player/` | Recording and playing the original effects: `fxbatch*.py` drive the Switcher in the emulator through every effect and trace what the card sees, `fxsplit*.py` cut the traces into one field script per effect and speed, `fxs.py`/`fxs3.py` define the script formats. |
| `tools/` | `toaster-ndi`, the NDI sender that WinUAE's Toaster card talks to over a pipe; `fxrender`, a command-line effect player; `fsfile_test`. |
| `DESIGN.md`, `STATUS-*.md` | Design notes and status. |

The emulator-side half, a special monitor for WinUAE, lives in a WinUAE fork; the OBS plugin is
[obs-nt-toaster](https://github.com/jfoust2/obs-nt-toaster).

## What you bring

Nothing of NewTek's is in this repository. The Switcher panel pictures (`shell/skin*.dat`), the
effect-grid icons and labels (`shell/grid*.dat`) and the effect recordings (`player/scripts/`) are
built from your own Toaster software with the scripts in `shell/`, `shell/skin/` and `player/`,
run against the Copperline fork with your Toaster installation; `shell/README.md` says how. The
shell runs without them, with plain buttons and an empty grid.

## Licence

GPL-3.0-or-later; see `COPYING`. libtoastercard is a port of the Copperline Toaster fork's model
(GPL-3.0-or-later), and the rest of this repository builds on it. The Video Toaster and its
software are NewTek's; this is an independent re-implementation, made for the NewTek 40th
anniversary.
