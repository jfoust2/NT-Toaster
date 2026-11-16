# NT-Toaster

A NewTek Video Toaster in software: the 1990 card and the Toaster 4000 card as a C model, a
native Windows switcher built on it, the tools that record the original effects from the real
Switcher software running in an emulator, and the pieces that put the card into WinUAE and OBS.

| Part | What it is |
|---|---|
| `libtoastercard/` | The card model in C: composite framestore banks, line headers and latched registers, the four input lines, wipes, digital video effects, Toaster framestore files. A module-by-module port of the Toaster model in the [Copperline Toaster fork](https://github.com/TronMetatron/Video-toaster-flyer), verified CRC-exact against it frame by frame on field traces of Switcher 4.2, 4.06 and Toaster 2.0. Builds as a DLL, a static library, and a test binary (`build_*.bat`). `tests/` holds the C unit tests and the Python trace replay. |
| `shell/` | NT-Toaster, the Windows switcher: four input tiles fed by files, cameras, streams, the desktop or NDI; the Switcher panel; Program and Preview with recording, streaming and NDI out. One C file, Win32/GDI, ffmpeg for decoding and encoding. `remote.c` adds a remote-control port that speaks the Switcher's 1990 ARexx verbs and the 1991 ToastMaster serial protocol ([REMOTE.md](shell/REMOTE.md)). |
| `player/` | Recording and playing the original effects: `fxbatch*.py` drive the Switcher in the emulator through every effect and trace what the card sees, `fxsplit*.py` cut the traces into one field script per effect and speed, `fxs.py`/`fxs3.py` define the script formats. |
| `tools/` | `toaster-ndi`, the NDI sender that WinUAE's Toaster card talks to over a pipe; `fxrender`, a command-line effect player; `fsfile_test`; `remote/nttoaster.py`, the Python client of the remote port. |
| `DESIGN.md`, `STATUS-*.md` | Design notes and status. |

The emulator-side half, a special monitor for WinUAE, lives in a WinUAE fork; the OBS plugin is
[obs-nt-toaster](https://github.com/jfoust2/obs-nt-toaster).

## What is NewTek's here, and what you bring

The Switcher panel pictures (`shell/skin20.dat`, `shell/skin31.dat`, and the captures under
`shell/skin/shots/`) and the effect-grid icons and labels (`shell/grid20.dat`, `shell/grid31.dat`)
are NewTek's artwork, photographed from the Toaster 2.0 and Toaster 3.1 Switchers running in the
Copperline fork. The 3.1 set comes from the software NewTek let DiscreetFX publish as the
[Open Video Toaster](https://www.discreetfx.com/openvideotoaster.html) 4.3 install media; the 2.0
set is from the 1991 software, included with NewTek's permission. The scripts in `shell/`,
`shell/skin/` and `player/` rebuild both sets from your own installation (`shell/README.md` says
how), and the shell runs without them, with plain buttons and an empty grid.

The effect recordings the shell plays (`player/scripts/`, about a gigabyte) are not in the
repository: `player/fxbatch*.py` and `fxsplit*.py` record them from your own Toaster effects in
the Copperline fork. Nothing else of NewTek's is needed: no ROM, no Switcher binary.

## Licence

GPL-3.0-or-later; see `COPYING`. libtoastercard is a port of the Copperline Toaster fork's model
(GPL-3.0-or-later), and the rest of this repository builds on it. The library alone is also offered
under GPL-2.0-or-later, with the fork author's permission (`libtoastercard/README.md`, Licence), so
that it can be built into WinUAE. The Video Toaster and its
software are NewTek's; this is an independent re-implementation, made for the NewTek 40th
anniversary.
