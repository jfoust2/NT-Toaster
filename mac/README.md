# NT-Toaster for the Mac

The web version's engine (`web/engine/web_engine.c` over `libtoastercard` and `shell/panel.c`) in a native AppKit
window: the Toaster 2.0 Switcher screen, Preview over Program, and four inputs underneath. Universal (Apple Silicon and Intel), macOS 14 or later.

## Build

    mac/build.sh [DIST]

Needs the Command Line Tools (or Xcode) and a built web `dist/` folder (`web/build.py`, `pack.py`, `media.py`;
default `../web/dist`). Its `assets/`, `scripts/` and `media/` are copied into the app, about 87 MB.
The result is `mac/build/NT-Toaster.app`, ad-hoc signed. The engine is compiled with `-ffp-contract=off`, which keeps
it bit-identical to the Windows and web builds.

## Sign and send

    mac/sign.sh

This signs the app with the Developer ID certificate in the keychain and runs `package.sh`. It then has Apple notarize
the `.dmg` (notarytool profile `nt-notary`) and staples the ticket to it.
- Run it in Terminal on the Mac's own desktop. Over ssh or a remote-desktop terminal, codesign fails with
  `errSecInternalComponent`.
- `package.sh` alone makes an unsigned `.dmg`, which needs "Open Anyway" in Privacy & Security on the first launch.

## Use

- **Panel**: click as on the Amiga. Drag the T-bar. Ctrl-click or right-click the F tab for page G, and DV1/DV2 to load a framestore.
- **Inputs**: click = Preview, click again = TAKE. Right-click or Ctrl-click = choose a clip, a framestore or a movie file.
- **Keys** (as the Windows shell): 1-6 Program, Q W E R T Y Preview, B/N background, Return TAKE, Space AUTO,
  S M F speed, Z FREEZE, PgUp/PgDn pages, A sound.
- Sound follows the transition, as on the web.

Test hook: `NT-Toaster.app/Contents/MacOS/NT-Toaster --at SECS ACTION ...` runs invisibly; actions are `cell:N`, `auto`,
`take`, `prev:N`, `main:N`, `speed:S`, `freeze`, `tbar:0.5`, `tbarup`, `snap:PATH.png` and `quit`.
