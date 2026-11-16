# NT-Toaster shell (alpha 5)

A native Windows switcher built on `libtoastercard` (the C card model). One source file,
`nt-toaster.c`, Win32/GDI, no dependencies beyond `ffmpeg.exe` for decoding and recording.

    build.bat                       builds build\nt-toaster.exe
    ..\..\demo\nt-toaster.bat       starts it on the original card
    ..\..\demo\nt-toaster-4000.bat  starts it on the Toaster 4000 card

## What is on the screen

The window is three columns: the four input tiles, the Switcher panel, and the Program and Preview
monitors with the output buttons under Program. The panel is the Toaster 4000 Switcher's own screen
(716x484) shown pixel for pixel, enlarged by a whole number (1x on a 1080p screen, 2x where it fits;
View menu or `--scale`), never filtered sideways. By default it stands at the TV aspect, 569 rows for
484 lines, because the Toaster's 752x480 raster fills a 4:3 picture and every row is 1.175 times taller than
it is wide, as on the Toaster's own monitor (and in Copperline's "tv" mode); rows are blended, columns are
not. View > Square pixels shows the 716x484 exactly (`--aspect tv|square`, ini key `aspect`).

| Part | What it does |
|---|---|
| Four input tiles (left) | Drop a video file, a picture or a folder on a tile, or right-click it: a camera or capture device (DirectShow), a network stream (SRT, RTMP, RTSP, HTTP), the desktop or a window, an NDI source. Click a tile to put it on Preview. Sound of each input is decoded too (for a camera, pick its sound device in the same menu). |
| Effect grid, tabs A-F (2.0) or A-I (3.1) | The Toaster's own grid and croutons. Dimmed croutons have no recording yet. Rest the pointer on a crouton for its name and the speeds recorded (View menu turns the tips off). |
| PROGRAM / PREVIEW rows | Inputs 1-4, and BKG (the background matte) on the 2.0 panel; the 3.1 panel has no BKG button, so there the matte is on keys B / N and in the Switcher menu. |
| TAKE, AUTO, S M F | Cut; run the selected effect; speed. Selecting an effect sets its own default speed, as the Switcher does. |
| T-bar | Drag to scrub the selected effect by hand. Let go at the bottom to finish, at the top to cancel; AUTO finishes from where the bar stands. |
| DV1, DV2, FREEZE | The card's two framestore banks on either bus (keys 5 6 for Program, T Y for Preview). FREEZE (Z) grabs the Program picture into DV1 and shows it; FREEZE again puts the old source back. Right-click DV1 or DV2 (or the Switcher menu, or LOAD and the two icons on the 2.0 panel) to load a Toaster framestore file into it or save it as one. Both on-disk forms load: Toaster 1.0 (FORM ACBM 736x241, 32 planes) and Toaster 2.0 / 4000 (FORM ILBM 752x480, 16 planes, plain or ByteRun1); the save dialog's file type chooses the form written. A framestore is the card's own 4 fsc composite sample stream, so a file goes into a bank as it is and comes out the same bytes (verified on John's 80 framestores: every one loads, decodes to within a few levels of his reference decodes, round-trips, and 44 of the 45 uncompressed originals come back byte for byte). Loaded files are remembered in the ini; `--dv1 FILE` / `--dv2 FILE` load them at start. |
| The rest of the original screen | The Switcher's controls NT-Toaster cannot do yet (DV3, overlay, the other programs) stay on the panel, inactive, and say what they are when clicked or hovered. |
| Program, Preview | The card's two outputs, as its two jacks. Right-click Program for what the Toaster never had: its own window (O; double-click or F11 there for full screen), Record (F9), Stream (F10) and the stream address, NDI, Sound (A) and whether sound follows a transition or holds on the old source until it ends. The line under Program names what is live (WINDOW, REC 1:23, STREAM, NDI, MUTED) with the sound level. Right-click Preview for its own window (Shift+O). Recordings go to `recordings\program-<date>-<time>.mp4` (640x480 H.264 + AAC); the stream is 960x720 H.264 3 Mbit/s + AAC to an RTMP, SRT, UDP or RTSP address (asked for once, or `--stream URL`); NDI needs the NDI runtime from ndi.video. |
| Menus | Output (the same, Quit), Switcher (Take, Auto, background matte), Card (original 1990 card with the Toaster 2.0 effects, or Toaster 4000 card with the 3.1 effects), View (panel 1x / 2x, TV aspect or square pixels, tips), Help (About: the story, credits and keys). |
| AUTO on a holding effect | Frames, borders and loops come on and hold; AUTO again takes them off (the real Switcher needed a mouse button). |
| Sound | Audio follows video: you hear the input on Program, cross-faded during a transition. |

Keys: `1-4` Program, `5` `6` DV1 / DV2 on Program, `Q W E R` Preview, `T` `Y` DV1 / DV2 on Preview, `B` / `N` background on Program / Preview, `Ctrl+Q W E R T Y U` Overlay, `X` key black / white, `[` `]` clip, `Z` FREEZE, `Enter` TAKE,
`Space` AUTO, `S M F` speed, `PgUp/PgDn` page, `A` sound, `C` card, `O` Program window, `F9` record,
`F10` stream, `F1` about, `Esc` quit.

Settings (the four sources, the stream address, the panel scale and aspect, tips) persist in `nt-toaster.ini` beside the program.

Command line: `--card 2000|4000`, `--in1 SOURCE` .. `--in4 SOURCE` (a path, a URL, `dshow:Camera`, `desktop`, `window:Title`, `ndi:Name`), `--stream URL`, `--scale 1|2`, `--aspect tv|square`, `--dv1 FILE --dv2 FILE`, `--main N --prev N`, `--scripts ROOT` (the folder holding
`2.0\` and `3.1\`), `--ffmpeg EXE`, `--recordings DIR`, `--mute`, and for unattended checks
`--selftest SECONDS --snapshot PREFIX` (runs effects by itself, silently, and saves its own rendering
as `PREFIX-n-*.bmp` plus `PREFIX-stats.txt`; it never captures the screen).

Remote control: `--remote PORT` (or `remote_port=` in the ini) opens a command port that speaks the Toaster 2.0
Switcher's ARexx verbs (`GRID A31`, `AUTO`, `TAKE`, `TBAR 256`, `FMLD 17`, `STAT MAIN`...) as plain lines and in the
1991 ToastMaster serial framing, plus files in and out (framestores, pictures of Program); `--remote-com COM3` does
the same on a serial port. `REMOTE.md` has the whole vocabulary; `tools\remote\nttoaster.py` is the client.

## How it works

* Each input is one `ffmpeg` child: raw 752x480 RGBA at 29.97 on a pipe, 48 kHz stereo over a local
  TCP socket. A mixer thread plays the inputs through `waveOut` with gains that follow Program.
* The engine runs one card field every 1/59.94 s. Idle fields carry the Switcher's bus header burst;
  an effect is a recorded *field script* (`player\scripts\2.0\*.fxs`, `3.1\*.fxs`) played through
  `tc_fx_play_field`, which rewrites the video-source codes for the buses in use. On the 4000 card
  the idle and cut fields are a recording too (`3.1\_cut.fxs`).
* The T-bar plays the slowest recording of the effect: forward by playing fields, backward by
  cutting back to Program and replaying from the start (a field takes well under a millisecond).
* Recording feeds a second `ffmpeg`: Program frames down its stdin at real time, the mixed sound over
  a socket through a queue, so the encoder never holds the mixer up.

Input geometry: the card's 752x480 raster is the whole 4:3 picture (its pixels are not square), so a 4:3
source fills it, a 16:9 one is letterboxed into a 360-line band, a narrower one pillarboxed; a file's own
pixel aspect counts (a 720x480 DV file is 4:3 and fills the raster).

## The look

The Switcher's screen is composed by `shell/panel.c`, a module with no window system in it: it loads a skin,
composes the screen for a state (card, page, selection, buses, speed, running, frozen, T-bar) into any 716x484
pixel buffer, answers what is under a point, turns a T-bar drag into a position and resamples to the TV
aspect. The Win32 shell draws through it, and an OBS dock can draw the same pixels.


Each card shows its own Switcher's screen: the Toaster 2.0 Switcher for the original card, the Toaster 4000
Switcher (3.1) for the 4000 card, both 716x484. `skin/vtshots20.py` and `skin/vtshots31.py` photograph the
emulated Switchers at native resolution in several states through the emulator's control port (pages,
lit buttons, speeds; the pointer is driven off the screen with mouse deltas first), and `skin/mkskin20.py` /
`skin/mkskin31.py` cut `skin20.dat` / `skin31.dat` out of the pictures: the whole screen as the background
(`panel`), every crouton of every page, the bus buttons, tabs, TAKE, AUTO, S M F lit and unlit, the T-bar's
slot and handle, and the lit recolouring itself (`litmap`: the 2.0 panel lights a button by inverting it,
the 4000 one turns it yellow). Both Switcher screens are interlaced, two static fields a line apart, and
the emulator's native capture weaves them onto the wrong rows of each pair, which breaks every fine stroke
(digits, the scissors, dithered croutons); the cutters swap the rows of each pair back, which gives exactly
the picture the emulator's deinterlacer shows (`skin/vtfields20.py` takes rapid consecutive fields to check
this). The shell has a position table per panel (`g_panel20`, `g_panel31`) and draws
the live parts over the background on the Toaster's pixel grid, then enlarges the result by a whole number,
so nothing is resampled; the information strip, monitor titles and output buttons are drawn at screen
resolution. The process is DPI-aware, so Windows never stretches the window either. Everything on the
original screens that NT-Toaster cannot do yet stays visible and inactive (2.0: the program buttons, the
OVERLAY row, DV1/DV2, the framestore and name boxes, FREEZE; 3.1: SETUP, DV1-3, FREEZE, GRAPHICS,
SUPERIMPOSE). Without a skin file the panel falls back to drawn buttons and the grid file's icons.

## The Overlay bus: the luminance key

On the 2.0 screen the OVERLAY row, the scissors and the clip box are live. A source selected on the Overlay row is
keyed over Program by its own brightness, as the Toaster 2.0 manual describes it: key black (scissors dark) keeps the
overlay's parts brighter than the clip and cuts the darker ones away, key white keeps the darker parts; the clip
(0 to 257, 0 and 257 = off) is the threshold, dragged up and down on its number or stepped with `[` and `]`. Clicking the
lit overlay source again takes the key off. The card's own keyer does the work (CDS LUMKEY, LK, LKA and the invert bit,
set exactly as the 2.0 Switcher sets them, captured 2026-11-15); the one liberty is the fill: the Switcher routes an
analog overlay through DV1 with the digitiser pointed at it, which the card model cannot show live, so NT-Toaster
feeds the overlay source itself as the fill. A transition's own recorded headers take the key off while it runs; it
comes back after. The 3.1 screen's SUPERIMPOSE section is still inactive.

## The banks during effects

The recorded effects come from a Switcher in its live state, where the card refreshes the banks from the input every
field, and the DVEs grab Program into a bank to fly it. Here DV1 and DV2 hold stills you loaded or froze, so the card is
told to ignore the live refresh (`tc_card_set_live_record`) and the shell saves both banks when a transition starts and
puts them back when it ends: a flying DVE still flies the grab, and the framestore is there again afterwards.

## Page G: NT-Toaster's own page

The 2.0 grid has a seventh page, G, that the Amiga never had: its first row holds the wipes made for the NewTek 40th
(NewTek N, NewTek Logo, NewTek 40!, Commodore, Vizrt, Vizrt Spin, Vermeer, Laura; see `tools/effects/MAKING-WIPES.md`).
It has no tab: Ctrl-click the F tab (or Ctrl+PgDn, or `CHGR G` over the remote) and F stays lit while you are there. Pages A to F are the Toaster 2.0 project as shipped
(`000.PJ.System2.0`), with A31 to A33 back to Sheep, Tear Page and Flying Ace. In the emulator the same eight wipes are
project `004.PJ.NewTek40`, since NT-Toaster has no projects: its grid is `grid20.dat` (made by `mkassets.py` from
`player/slots20.json` and the effect files) and one recorded field script per cell and speed in `player/scripts/2.0`.

## The grid files

The grid files in the repository were built from the author's Toaster 2.0 and 3.1 installs with
these scripts; run them on your own install to rebuild or extend them.

* `mkassets.py` writes `grid20.dat` from the Toaster 2.0 effect modules (labels and the 80x48
  four-colour button pictures).
* `mkassets31.py` writes `grid31.dat` from the Toaster 3.1 project file (`000.PJ.System4000`: 288
  cells, variable-size records). The 3.1 modules keep their button pictures in another form, so the
  pictures are cropped from pictures of the emulated Switcher's own screen showing each grid
  (`--shots DIR` with `grid31-A.png` .. `grid31-I.png`, made with the capture tools).

## Verified so far

NDI out and in (`nt_ndi.c`, the NDI 6 runtime loaded at run time from NDI Tools) were checked with a loop:
Program sent as "NT-Toaster Program" and received on input 4, picture and sound. Streaming and URL
inputs were checked over UDP on this PC. Desktop and window capture and real cameras are untested here.

## Not there yet

DV3, the 4000's SUPERIMPOSE keyer, a virtual
camera of our own (use OBS Virtual Camera on the Program window meanwhile), the 4.x effects. Of the 3.1
effects, Noisy Trails (F41) and Infinite Trail Black (F44) are not recorded: they work through the
framestore, which the field scripts do not carry yet; the other 285 are there at all three speeds.
