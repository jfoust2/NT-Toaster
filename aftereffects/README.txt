NT-Toaster Wipes 0.2.0 for After Effects
========================================

The Video Toaster's transitions in Adobe After Effects: all 192 wipes and digital effects of the Toaster 2.0
Switcher, pages A to F, plus page G, the wipes made for NewTek's 40th anniversary. They are not look-alikes. Each one
is the real Switcher's own control data, recorded field by field from the Toaster software running on an emulated
card, and played back through NT-Toaster's model of the 1990 Toaster card.

For After Effects on 64-bit Windows (made and tested with After Effects 2027).


Installing
----------
1. Quit After Effects (and Premiere Pro, if it is open).
2. Unzip the whole download into a folder of its own.
3. Double-click install.cmd. Windows asks whether to allow it to make changes; say Yes. It copies
   "NT-Toaster Wipes.aex" into Adobe's shared plug-in folder,
       C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore
4. Start After Effects. The effect is under Effect > NT-Toaster > NT-Toaster Wipes. You can also type "Toaster" in
   the Effects & Presets panel.

To update, do the same with the newer download. To uninstall, run "install.cmd remove" from a command prompt in
this folder, or delete NT-Toaster Wipes.aex from the folder above.

If you prefer to copy it yourself: in an administrator PowerShell,
    Copy-Item "NT-Toaster Wipes.aex" "C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore\"


The quickest way to see it
--------------------------
In After Effects, choose File > Scripts > Run Script File..., and open "Make test comp.jsx" from this folder.

It makes two compositions from the two sample clips in the samples folder, "Toaster wipe - Authentic" and "Toaster
wipe - Clean", with a Toaster wipe from 2 to 4 seconds. Press the Spacebar to play, or drag the playhead across 2 to 4
seconds. Click the top layer and its settings show in the Effect Controls panel (Window > Effect Controls): change
Effect to try the other wipes.


Making a transition with your own clips
---------------------------------------
A transition needs two layers, the outgoing one (the picture you are leaving) and the incoming one (the picture you
are going to). The effect goes on the outgoing layer, and you tell it which layer is the incoming one.

1. Put both clips in a composition so that they overlap in time, the outgoing clip on the layer ABOVE the incoming
   one.
2. Select the outgoing layer and choose Effect > NT-Toaster > NT-Toaster Wipes.
3. In Effect Controls, set Incoming Layer to the incoming clip.
4. Pick a wipe from the Effect list.
5. Move the playhead to where the transition should start, set Transition Completion to 0 % and click the stopwatch
   beside it. Move to where it should end and set Transition Completion to 100 %.

Before the first keyframe the outgoing clip plays untouched; after the last one you see only the incoming clip. Trim
the outgoing layer at the end of the transition if you like; it makes no difference to the picture.

Instead of keyframes, you can let the wipe run at the Toaster's own pace: set Timing to "Toaster real time from
Start" and Start to the second, in the outgoing layer's own time, where it should begin. Each wipe then takes as long
as it did on the real Switcher at the chosen speed.


The settings
------------
Effect          The wipe, in the Switcher's order, page A to page G (the lines between them mark the pages). The
                names are the Toaster's own. "(DVE)" marks the effects that move the picture: flips, spins, page
                turns, trajectories and the like.
Transition Completion
                How far through the wipe, 0 to 100 %.
Incoming Layer  The layer the wipe goes to.
Mode            Authentic: the Toaster card's own picture. The two layers go into the card as 752 x 480 NTSC
                video and what comes out is scaled back up to your layer, with the softness and colour of
                composite video. This is exactly what a Toaster showed.
                Clean: the wipe's pattern, borders and colours, applied to your layers at their full resolution.
                Use it when the transition should stay sharp in HD or 4K.
                The DVE effects move the picture through the card, so they are Authentic in both modes.
Recording       The wipe's own default speed, or its slow, medium or fast recording. With keyframed completion it
                only changes how many steps the wipe has: slow is the smoothest.
Timing          Transition Completion (keyframes), or Toaster real time from Start.
Start (seconds) Where the wipe starts, for the Toaster real time timing.
Frame           Stretch to the layer: the Toaster's 4:3 picture fills a wide layer. 4:3 in the middle: it keeps
                its shape, with black at the sides.

It works in 8-bit and 16-bit projects (File > Project Settings).


Good to know
------------
- Each frame is worked out from the start of the wipe, the way the card played it, so the first playback is slow. A
  typical frame takes a tenth of a second in Authentic mode and a third of a second in Clean; the slowest wipe (Spin
  Explode at slow speed, near its end) about 2 seconds. After Effects keeps the frames it has made, so the second
  playback is quick.
- The wipe takes the incoming layer's own picture, with its masks and effects, and stretches it to the size of the
  outgoing layer. The incoming layer's position, scale and rotation in the composition are not used. Clips of the
  same size work best. If they differ, or are moved or scaled, pre-compose each of the two layers (Layer >
  Pre-compose, "Move all attributes into the new composition"): both then have the composition's size.
- Premiere Pro also loads plug-ins from this folder and lists NT-Toaster Wipes as an ordinary video effect. It has
  not been tested there.
- There is no Mac version yet.

If it is not in the Effect menu: check that NT-Toaster Wipes.aex is in the folder named above, then quit and restart
After Effects.


About
-----
NT-Toaster Wipes is part of NT-Toaster, a software Video Toaster made for the NewTek 40th anniversary.
Web site:  https://videotoaster.app
Source:    https://github.com/jfoust2/NT-Toaster  (the aftereffects folder)

NT-Toaster is free software under the GNU General Public License, version 3 or later (COPYING.txt).

Thank you: to NewTek and Tim Jenison. The Video Toaster, its Switcher and its effects are NewTek's, used with
permission. To the Copperline and WinUAE projects. The sample clips: "Video Toaster Revolution" by NewTek, and
"Stoplight Apocalypse" by Milwaukee's So Zuppy (sozuppy.com).

NT-Toaster was made by John Foust and his friend Claude.
