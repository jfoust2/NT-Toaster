# SPDX-License-Identifier: GPL-3.0-or-later
"""The clips the web page offers as sources: each input file is cut to a loop of a given length and encoded as the
page wants it (H.264 yuv420p 640x480 29.97 fps, a keyframe every second, AAC, faststart, letterboxed into 4:3 the
way the card's raster is), into web/dist/media/ with media/index.json listing them.

    python media.py [--seconds N] [--out DIR] FILE [FILE ...]
    python media.py                                  the site's clips (DEFAULT_CLIPS below) and what the inputs show at start (START)
    python media.py --add FILE [--name NAME] [--seconds N]   one more clip after those already there (the others are kept)

Every clip is in each input's source menu; START (written into media/index.json) says what inputs 1-4 show when the
page opens: a clip by name or a framestore by label (assets/index.json). Without it the first four clips start.

The clips are data for the site, not part of the repository (dist/ is ignored); serve media/ with
Access-Control-Allow-Origin if it lives on another host (R2), or the page cannot read the pixels."""
import glob, hashlib, json, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
FFMPEG = os.path.join(ROOT, 'shell', 'build', 'ffmpeg.exe')
DEMO = r'C:\claude\toaster\demo\media'
# the site's clips: (source file, name in the menu, seconds from its start)
DEFAULT_CLIPS = [
    (os.path.join(DEMO, 'NewTek', 'Video Toaster Revolution 6m30-6m50.mp4'), 'NewTek: Video Toaster Revolution', 20),
    (os.path.join(DEMO, 'Input 2', 'So Zuppy - Plea (Official Video).mp4'), 'So Zuppy - Plea (Official Video)', 60),
    (os.path.join(DEMO, 'Input 3', 'clip1-testpattern.mp4'), 'clip1-testpattern', 60),
    (os.path.join(DEMO, 'Input 4', 'clip2-mandelbrot.mp4'), 'clip2-mandelbrot', 60),
]
# what inputs 1-4 show when the page opens
START = [{'clip': 'NewTek: Video Toaster Revolution'}, {'clip': 'So Zuppy - Plea (Official Video)'}, {'fs': 'Babylon5'}, {'clip': 'clip2-mandelbrot'}]

def arg(name, default):
    if name in sys.argv: return sys.argv[sys.argv.index(name) + 1]
    return default

def main():
    seconds = int(arg('--seconds', '60'))
    out = arg('--out', os.path.join(HERE, 'dist', 'media'))
    add, addname = arg('--add', None), arg('--name', None)
    values = {arg('--seconds', None), arg('--out', None), add, addname} - {None}
    files = [a for a in sys.argv[1:] if not a.startswith('--') and a not in values]
    given = '--seconds' in sys.argv
    if add: jobs = [(add, addname or os.path.splitext(os.path.basename(add))[0], seconds)]
    elif files: jobs = [(f, os.path.splitext(os.path.basename(f))[0], seconds) for f in files]
    else: jobs = [(f, n, seconds if given else s) for f, n, s in DEFAULT_CLIPS]
    ffmpeg = FFMPEG if os.path.exists(FFMPEG) else 'ffmpeg'
    os.makedirs(out, exist_ok=True)
    ipath = os.path.join(out, 'index.json')
    old = json.load(open(ipath)) if os.path.exists(ipath) else {}
    clips, first, start = [], 0, old.get('start', START) if add else (START if not files else None)
    if add:                                          # append: keep the clips already encoded
        clips = old.get('clips', [])
        first = len(clips)
    else:                                            # a fresh set: no clip files of an older, longer set left behind
        for f in glob.glob(os.path.join(out, 'clip*.m*')): os.remove(f)
    for k, (src, name, seconds) in enumerate(jobs, start=first):
        fn = 'clip%d.mp4' % (k + 1)
        dst = os.path.join(out, fn)
        # scale to fit 640x480 keeping the picture's aspect, pad to 4:3 (the raster), 29.97 fps, keyframe every second
        vf = 'scale=640:480:force_original_aspect_ratio=decrease,pad=640:480:(ow-iw)/2:(oh-ih)/2,fps=30000/1001,format=yuv420p'
        cmd = [ffmpeg, '-y', '-v', 'error', '-stats', '-i', src, '-t', str(seconds), '-vf', vf,
               '-c:v', 'libx264', '-profile:v', 'main', '-level', '3.1', '-preset', 'medium', '-crf', '23', '-maxrate', '2500k', '-bufsize', '5000k',
               '-g', '30', '-keyint_min', '30', '-sc_threshold', '0', '-c:a', 'aac', '-b:a', '128k', '-ar', '48000', '-ac', '2', '-movflags', '+faststart', dst]
        print(fn, '<-', src)
        r = subprocess.run(cmd)
        if r.returncode: sys.exit(r.returncode)
        # the sound alone: the page plays the videos muted (a phone lets any number of muted videos play, but only one
        # with sound) and plays this through Web Audio, kept in step with the video
        afn = 'clip%d.m4a' % (k + 1); adst = os.path.join(out, afn)
        r = subprocess.run([ffmpeg, '-y', '-v', 'error', '-i', src, '-t', str(seconds), '-vn', '-c:a', 'aac', '-b:a', '128k', '-ar', '48000', '-ac', '2', '-movflags', '+faststart', adst])
        if r.returncode: sys.exit(r.returncode)
        # each address carries a hash of the file: the clips are cached for a year, so a new clip under an old name must
        # get a new address or a browser keeps showing the old one
        h = lambda p: hashlib.sha1(open(p, 'rb').read()).hexdigest()[:10]
        clips.append({'name': name, 'url': 'media/%s?h=%s' % (fn, h(dst)), 'audio': 'media/%s?h=%s' % (afn, h(adst)), 'bytes': os.path.getsize(dst), 'seconds': seconds})
        print('   %d bytes' % os.path.getsize(dst))
    index = {'clips': clips}
    if start: index['start'] = start
    json.dump(index, open(ipath, 'w'), indent=1)
    print('%d clips in %s' % (len(clips), out))

if __name__ == '__main__':
    main()
