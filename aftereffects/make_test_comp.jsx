// SPDX-License-Identifier: GPL-3.0-or-later
// Builds a test of NT-Toaster Wipes in the open After Effects project: two sample clips in a 1920x1080 comp, the
// effect on the top one, Incoming Layer set to the one below, Transition Completion keyframed 0% at 2 s to 100% at
// 4 s. Two comps: Authentic and Clean. Run it with File > Scripts > Run Script File...
// The clips: the "samples" folder beside this script (the download), else the web version's demo clips (the source tree).
(function () {
    var MATCH = "NTTO Toaster 2.0 Wipes";
    var here = new File($.fileName).parent;
    var CLIPS = [
        [here.fsName + "/samples/Video Toaster Revolution.mp4", here.fsName + "/../web/public/switcher/media/clip1.mp4"],
        [here.fsName + "/samples/Stoplight Apocalypse.mp4", here.fsName + "/../web/public/switcher/media/clip2.mp4"]
    ];

    function importClip(paths) {
        for (var i = 0; i < paths.length; i++) {
            var f = new File(paths[i]);
            if (f.exists) return app.project.importFile(new ImportOptions(f));
        }
        throw new Error("Cannot find the sample clip " + new File(paths[0]).fsName +
                        ". Keep the samples folder beside this script, as it is in the download.");
    }
    function fill(layer, comp) {           // scale the 640x480 clip to the comp's height, centred
        var s = 100 * comp.height / layer.source.height;
        layer.property("ADBE Transform Group").property("ADBE Scale").setValue([s, s]);
    }
    function makeComp(title, mode, a, b) {
        var comp = app.project.items.addComp(title, 1920, 1080, 1, 8, 29.97);
        var incoming = comp.layers.add(b);
        var outgoing = comp.layers.add(a);          // added last, so it is on top
        fill(incoming, comp); fill(outgoing, comp);
        var fx = outgoing.property("ADBE Effect Parade").addProperty(MATCH);
        if (!fx) throw new Error("The effect " + MATCH + " is not installed (Effect > NT-Toaster > NT-Toaster Wipes).");
        fx.property("Incoming Layer").setValue(incoming.index);
        fx.property("Mode").setValue(mode);         // 1 Authentic, 2 Clean
        var c = fx.property("Transition Completion");
        c.setValueAtTime(2, 0);
        c.setValueAtTime(4, 100);
        comp.time = 3;
        return comp;
    }

    app.beginUndoGroup("NT-Toaster Wipes test");
    try {
        if (!app.project) app.newProject();
        var a = importClip(CLIPS[0]), b = importClip(CLIPS[1]);
        makeComp("Toaster wipe - Clean", 2, a, b);
        var first = makeComp("Toaster wipe - Authentic", 1, a, b);
        first.openInViewer();
        alert("Done. Two comps: 'Toaster wipe - Authentic' (open now) and 'Toaster wipe - Clean'.\n" +
              "The transition runs from 2 s to 4 s; the playhead is at 3 s, the middle of it.\n" +
              "Select the top layer (clip1) to see the effect's settings in Effect Controls.");
    } catch (e) {
        alert("NT-Toaster test: " + e.message);
    }
    app.endUndoGroup();
})();
