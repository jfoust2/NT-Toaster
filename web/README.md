# NT-Toaster on the web

The original card and the Toaster 2.0 effects in a browser: phone in landscape first, iPad and desktop too.
The engine is the same C as the Windows shell (`libtoastercard`, `shell/panel.c`) built to WebAssembly with
`engine/web_engine.c`, which re-expresses the shell's switcher logic (idle burst, TAKE, AUTO, T-bar, FREEZE,
holding effects, the banks around a transition, sound shares) without a window system. `site/app.js` owns the
canvases, the `<video>` inputs, Web Audio and the fetches.

## Build

    python build.py        engine -> dist/nt-toaster.js + .wasm (about 80 KB), page files copied with cache-busting hashes
    python pack.py         effect recordings -> dist/scripts/*.lzma + index.json (600 files, 48.5 MB); skin, grid, framestores -> dist/assets/
    python media.py        the demo clips -> dist/media/clip1-4.mp4 + index.json (640x480 H.264, 29.97, keyframe every second, AAC, faststart)

Emscripten is taken from `C:\claude\toaster\work\emsdk` (or `--emcc`). `pack.py` keeps scripts already packed.

The site: `python site.py` assembles `public/` from the text pages in `pages/` (Markdown: `index.md` is the home page,
`download.md` is /download/; `page.html` is the frame, `pages.css` the look, `img/` the pictures) and the Switcher, `dist/`
copied to `public/switcher/`, with `_headers` for Cloudflare's caching and `.htaccess` for Apache.

Run locally: `python -m http.server` in `public/`, open http://localhost:8000/ (file:// cannot fetch the wasm).
Deploy: `npx wrangler deploy` (from `web/`, after `npx wrangler login` once) puts `public/` on Cloudflare as static assets
(`wrangler.jsonc`; free plan: no file over 25 MB) at https://videotoaster.app/ and www.
The test copy at terak.net/toaster is retired: since 2026-11-30 it redirects (301, path kept) to videotoaster.app. If the clips move to R2,
change the URLs in `media/index.json` and serve them with `Access-Control-Allow-Origin`, or the page cannot read their pixels.

## Packed recordings

A script is the FXS2 container with its body left raw (bit 7 of the generation byte) and the whole file in one LZMA
stream (preset 6, 8 MB dictionary), prefixed with its raw length. That is about four times smaller than the zlib bodies.
The page fetches the selected cell's recording at the chosen speed, plus the slow one for the T-bar, on the first tap.
It keeps up to 48 MB of them in memory.

## Controls

- **Tiles**: tap = Preview, tap again = TAKE; long press or the ⋯ button = choose a source (camera, a file, a clip).
- **Panel**: pixel-exact Toaster 2.0 screen; every dead pixel belongs to the nearest live control. A crouton tap selects it, a second tap runs AUTO.
- **Page G**: long press on the F tab, Ctrl-click F, Ctrl+PgDn, or `#G` in the address.
- **Keys**: as the Windows shell.

Left out on purpose: the 4000 card and 3.1, the luminance key and Overlay row (shown but inactive), the remote port,
NDI, recording, framestore load/save dialogs.

## Check

    test\build_ref.bat     builds test/build/ref.exe: web_engine.c compiled natively with MSVC
    python test\check.py   drives the page headless (Playwright + Chrome, ?test hook) and compares every Program frame's hash
                           with ref.exe on the same pictures and recordings; --tbar scrubs instead of AUTO; renders
                           phone / desktop / portrait views to test/out/
