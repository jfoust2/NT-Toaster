NT-Toaster for the Mac
======================

The 1990 NewTek Video Toaster's Switcher, recreated in software: the Toaster 2.0 screen, its
effects as recorded from the real card, four video inputs, Program and Preview.

Needs an Apple Silicon Mac (M1 or later) with macOS 14 or later.

INSTALL
Drag NT-Toaster to the Applications folder.

The first time you open it, macOS will refuse, because it isn't signed by an Apple-registered
developer. Do this once:
  1. Double-click NT-Toaster and click Done (or OK) on the warning.
  2. Open System Settings > Privacy & Security, scroll down, and click "Open Anyway" next to
     NT-Toaster. Confirm with your password.
Or, in Terminal:  xattr -dr com.apple.quarantine /Applications/NT-Toaster.app

USE
- Click an effect to choose it; click it again (or AUTO, or Space) to run it.
- Drag the T-bar to run an effect by hand.
- The rows of buttons: OVERLAY, PROGRAM, PREVIEW sources (inputs 1-4, the two framestores DV1
  and DV2, background).
- Click an input picture at the bottom to put it on Preview; click it again to TAKE it to Program.
- Right-click an input picture to show a different clip, a framestore, or any movie file of yours.
- Right-click DV1 or DV2 on the panel to load a different framestore picture.
- Right-click the F tab for the hidden page G: the NewTek 40th anniversary party wipes.

Keys: 1-6 Program source, Q W E R T Y Preview source, Return TAKE, Space AUTO, S M F effect
speed, Z FREEZE, Page Up / Page Down for the effect pages, A sound on/off (also View > Sound).

NT-Toaster is free software under the GNU GPL version 3 (COPYING.txt). The Switcher art and
effects are NewTek's, used with permission.
