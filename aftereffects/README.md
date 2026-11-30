# NT-Toaster Wipes for After Effects

The Video Toaster 2.0's transitions as an After Effects effect: all 192 effects of pages A to F and NT-Toaster's
party page G, at slow, medium and fast. They are the real Switcher's control fields, recorded from the emulator and
played into NT-Toaster's model of the original card, the same as NT-Toaster, its OBS plug-in and its web version.
Everything is inside one file, `NT-Toaster Wipes.aex` (49 MB, Windows x64).

`README.txt` is the guide for users, the read-me of the download (NT-Toaster-Wipes-*-AfterEffects-win-x64.zip, made by
`work/release/tools/stage_ae.py`, with `install.cmd`, `Make test comp.jsx` and two sample clips). This file is the
developer's view.

## Install

`install.cmd` copies the .aex into After Effects' shared plug-in folder, asking for administrator rights
(`install.cmd remove` uninstalls). Or by hand, in an administrator PowerShell, then restart After Effects:

    Copy-Item "NT-Toaster Wipes.aex" "C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore\"

It appears as **Effect > NT-Toaster > NT-Toaster Wipes**. Premiere Pro also loads it from that folder, as an effect.

## Use

1. Put the incoming clip on a layer under the outgoing one and apply NT-Toaster Wipes to the outgoing layer.
2. Set **Incoming Layer** to the incoming clip, pick an **Effect**, and keyframe **Transition Completion** from 0 % to 100 %.
   At exactly 0 % the outgoing layer passes through untouched, at 100 % the incoming layer is shown.
3. Or set **Timing** to *Toaster real time from Start* and **Start** to the second (in layer time) where the transition
   begins: it then runs at the Switcher's own pace, 59.94 fields a second.

| Parameter | |
|---|---|
| Effect | pages A to F and G in the Switcher's order; (DVE) marks the effects that move the picture |
| Mode | *Authentic*: the card's own Program picture, 752 x 480 composite NTSC, scaled to the layer. *Clean*: the effect's per-pixel mix of the two layers, with the colours the Switcher adds, applied at the layers' own resolution. DVEs play Authentic in both modes |
| Recording | the effect's default speed, or the slow, medium or fast recording. With keyframed completion the speed only changes how many distinct steps there are; slow is the smoothest |
| Frame | stretch the Toaster's 4:3 picture to the layer (default), or keep it 4:3 in the middle with black at the sides |

8 and 16 bits per channel. Each frame is rendered from the start of the effect on a fresh card, so frames can render
in any order and on several threads. A typical frame takes about 0.1 s (Authentic) or 0.3 s (Clean); the slowest, the
end of Spin Explode at slow speed, about 0.7 s and 2 s.

## How Clean works

The effect is played three times with flat pictures: both inputs black, the outgoing one grey, the incoming one grey.
The differences give, per pixel, how much of each source Program shows (alpha, beta) and what the Switcher added of its
own (gamma: matte colours, borders, glints), and the effect is applied as `alpha * A + beta * B + gamma` to the layers.
That is exact in form for wipes, dissolves and overlays. An effect that moves the picture cannot be written that way;
`tw_test classify` finds those at build time by playing each effect with ramps as inputs and checking whether the ramp
is still where it was (74 of 200 move it; the scores separate cleanly, see `classify-2.0.txt`), and the pack marks them.

## Build

    python pack_ae.py                     recordings -> build\scripts.bin (from web\dist\scripts, made by web\pack.py)
    build_test.bat                        build\tw_test.exe, the core run natively
    build\tw_test.exe classify --write    marks the effects that move the picture (about 3 minutes)
    build.bat                             build\NT-Toaster Wipes.aex (AE_SDK = the SDK's Examples folder;
                                          default %USERPROFILE%\Downloads\AfterEffectsSDK_27.0.0_win\AfterEffectsSDK\Examples)

Checks without After Effects: `build\tw_test.exe render CELL S|M|F A.ppm B.ppm OUT 0.25 0.5 0.75` writes Authentic and
Clean frames at 752 x 480; `host_test.cpp` is a stand-in host that loads the .aex, prints its parameters and renders
1920 x 1080 frames through `EffectMain` (8 and 16 bpc).

## Files

- `tw_core.c/.h`: the pack, the shared recordings cache, Authentic and Clean renders, the classifier. No After Effects.
- `NTToasterWipes.cpp`, `NTToasterWipesPiPL.r`: the After Effects effect.
- Uses `libtoastercard` and the LZMA decoder in `libtoastercard/lzma` (public domain, from the LZMA SDK).

The After Effects SDK is Adobe's and is not included; the plug-in is built against its headers.
