title: NT-Toaster Wipes for After Effects
description: The Video Toaster 2.0's wipes and digital effects as an Adobe After Effects plug-in for Windows, played by a model of the real Toaster card.

# NT-Toaster Wipes for After Effects

The Video Toaster's transitions in Adobe After Effects: all 192 wipes and digital effects of the Toaster 2.0
Switcher, pages A to F, plus page G, the wipes made for NewTek's 40th anniversary. They are not look-alikes. Each one
is the real Switcher's own control data, recorded field by field from the Toaster software running on an emulated
card, and played back through NT-Toaster's model of the 1990 Toaster card.

![Three Toaster transitions between two clips in After Effects](img/aftereffects.jpg)

For After Effects on 64-bit Windows (made and tested with After Effects 2027). There is no Mac version yet.

<p><a class="button" href="https://github.com/jfoust2/NT-Toaster/releases/latest">NT-Toaster Wipes for After Effects (.zip)</a></p>

## Installing

1. Quit After Effects, and Premiere Pro if it is open.
2. Unzip the whole download into a folder of its own.
3. Double-click `install.cmd`. Windows asks whether to allow it to make changes; say Yes. It copies
   `NT-Toaster Wipes.aex` into Adobe's shared plug-in folder, `C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore`.
4. Start After Effects. The effect is under **Effect > NT-Toaster > NT-Toaster Wipes**, or type "Toaster" in the
   Effects & Presets panel.

To uninstall, run `install.cmd remove` from a command prompt in that folder, or delete `NT-Toaster Wipes.aex` from
Adobe's plug-in folder.

## The quickest way to see it

In After Effects, choose **File > Scripts > Run Script File...** and open `Make test comp.jsx` from the download. It
makes two compositions from the two sample clips, *Toaster wipe - Authentic* and *Toaster wipe - Clean*, with a
Toaster wipe from 2 to 4 seconds. Press the Spacebar to play. Click the top layer to see the effect's settings in the
Effect Controls panel, and change **Effect** to try the other wipes.

## A transition with your own clips

A transition needs two layers: the outgoing one, the picture you are leaving, and the incoming one, the picture you
are going to. The effect goes on the outgoing layer, and you tell it which layer is the incoming one.

1. Put both clips in a composition so that they overlap in time, the outgoing clip on the layer above the incoming
   one.
2. Select the outgoing layer and choose **Effect > NT-Toaster > NT-Toaster Wipes**.
3. In Effect Controls, set **Incoming Layer** to the incoming clip.
4. Pick a wipe from the **Effect** list.
5. Move the playhead to where the transition should start, set **Transition Completion** to 0 % and click the
   stopwatch beside it. Move to where it should end and set it to 100 %.

Instead of keyframes, you can let the wipe run at the Toaster's own pace: set **Timing** to *Toaster real time from
Start*, and **Start** to the second where it should begin.

## The settings

- **Effect**: the wipe, in the Switcher's order, pages A to G, with the Toaster's own names. *(DVE)* marks the effects
  that move the picture: flips, spins, page turns and trajectories.
- **Transition Completion**: how far through the wipe, 0 to 100 %.
- **Incoming Layer**: the layer the wipe goes to.
- **Mode**: *Authentic* is the Toaster card's own picture: the two layers go through the card as 752 x 480 NTSC video,
  with the softness and colour of composite video, exactly what a Toaster showed. *Clean* applies the wipe's pattern,
  borders and colours to your layers at their full resolution, sharp in HD or 4K. The DVE effects move the picture
  through the card, so they are Authentic in both modes.
- **Recording**: the wipe's default speed, or its slow, medium or fast recording. With keyframes, slow gives the
  smoothest steps.
- **Timing** and **Start**: keyframed completion, or the Toaster's real time from a start second.
- **Frame**: stretch the Toaster's 4:3 picture to a wide layer, or keep it 4:3 with black at the sides.

It works in 8-bit and 16-bit projects.

## Good to know

- Each frame is worked out from the start of the wipe, the way the card played it, so the first playback is slow: a
  tenth of a second a frame in Authentic mode, a third in Clean, up to two seconds for the slowest. After Effects
  keeps the frames it has made, so the second playback is quick.
- The wipe stretches the incoming layer's own picture to the size of the outgoing layer; the incoming layer's
  position, scale and rotation are not used. Clips of the same size work best. If they differ, pre-compose each of
  the two layers (**Layer > Pre-compose**, "Move all attributes into the new composition").
- Premiere Pro also lists NT-Toaster Wipes, as an ordinary video effect. It has not been tested there.

## Source

NT-Toaster Wipes is part of NT-Toaster, free software under the GNU GPL, version 3 or later. The source is in the
`aftereffects` folder of [NT-Toaster on GitHub](https://github.com/jfoust2/NT-Toaster). The Video Toaster, its
Switcher and its effects are NewTek's, used with permission.

[All downloads](download/) · [Back to the home page](../)
