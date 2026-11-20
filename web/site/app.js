/* SPDX-License-Identifier: GPL-3.0-or-later */
/* NT-Toaster on the web: the page around the engine (web/engine/web_engine.c, built to WebAssembly).
 *
 * The page owns what a browser has and C does not: the four <video> inputs (clips served here, the camera,
 * a file of the viewer's), the canvases (the Switcher panel, Program, Preview), the sound (Web Audio gains
 * that follow Program) and the fetches (the skin, the grid, the framestores, and one packed effect
 * recording per crouton and speed, on demand). Every field of video is one call into the engine.
 *
 * ?test in the address: no splash, no clock, no sound; window.NT drives the engine field by field
 * (web/test/check.py compares its Program frames with the native build of the same engine). */
'use strict';

const PW = 752, PH = 480;
const PANEL_W = 716, PANEL_H = 484, PANEL_TV_H = 569;
const CROP_X = 30, CROP_Y = 30, CROP_W = 662, CROP_H = 510;
const FIELD_HZ = 59.94;
const PHK = { NONE: 0, CELL: 1, TAB: 2, BUSP: 3, BUSV: 4, TAKE: 5, AUTO: 6, SPD: 7, TBAR: 8, DEAD: 9, FREEZE: 10, FSLOAD: 11, FSSAVE: 12, BUSO: 13, KEY: 14, CLIP: 15 };
const WG = { MAIN: 0, PREV: 1, PAGE: 2, SEL: 3, SPEED: 4, RUNNING: 5, FROZEN: 6, HOLDING: 7, LOADING: 8, FIELDS: 9, FRAMES: 10, PAGES: 11, TBAR: 12, DRAGGING: 13, BUSY: 14, PROGRESS: 15 };
const BUS_NAMES = { 1: 'input 1', 2: 'input 2', 3: 'input 3', 4: 'input 4', 5: 'DV1', 6: 'DV2', 7: 'BKG' };
const LONG_PRESS_MS = 500;
const SCRIPT_CACHE_BYTES = 48 << 20;

const $ = s => document.querySelector(s);
const params = new URLSearchParams(location.search);
const TEST = params.has('test');
const NT = window.NT = { test: TEST };

let M = null;                       // the wasm module
let manifest = null, assets = null, media = { clips: [] };
let audio = null, soundOn = false;          // sound starts muted: the SOUND button (or A) turns it on
let running = false, lastTick = 0, acc = 0;
let cellCodes = [];

// ---------------------------------------------------------------- wasm helpers
function withBytes(u8, fn) {
    const p = M._malloc(u8.length);
    M.HEAPU8.set(u8, p);
    try { return fn(p, u8.length); } finally { M._free(p); }
}
function cstr(p) { return M.UTF8ToString(p); }
function withCString(s, fn) {
    const n = M.lengthBytesUTF8(s) + 1, p = M._malloc(n);
    M.stringToUTF8(s, p, n);
    try { return fn(p); } finally { M._free(p); }
}
async function fetchBytes(url) {
    const r = await fetch(url);
    if (!r.ok) throw new Error(url + ': HTTP ' + r.status);
    return new Uint8Array(await r.arrayBuffer());
}
async function fetchJSON(url, optional) {
    const r = await fetch(url, { cache: 'no-cache' });        // the lists are rechecked every time; what they name is cached
    if (!r.ok) { if (optional) return null; throw new Error(url + ': HTTP ' + r.status); }
    return r.json();
}
// a zlib-packed asset: inflate in the wasm and hand the bytes to `fn(ptr, len)`
function inflated(u8, fn) {
    const n = withBytes(u8, (p, len) => M._we_inflate(p, len));
    if (n < 0) throw new Error('bad zlib stream');
    return fn(M._we_inflated(), n);
}

// ---------------------------------------------------------------- the inputs
// The videos play muted: a phone lets any number of muted videos play at once (and starts them without a tap even in
// Low Power Mode, or after any tap at all), but only one video with sound. The sound of each input is decoded on its
// own (a clip's .m4a, or the viewer's file) and played through Web Audio, kept in step with its video.
const inputs = [0, 1, 2, 3].map(n => {
    const tile = document.querySelector('.tile[data-n="' + n + '"]');
    const canvas = document.createElement('canvas'); canvas.width = PW; canvas.height = PH;
    const video = tile.querySelector('video');
    video.muted = true; video.defaultMuted = true; video.setAttribute('muted', ''); video.playsInline = true;
    return { n, tile, video, img: tile.querySelector('img'), nameEl: tile.querySelector('.name'),
             canvas, ctx: canvas.getContext('2d', { willReadFrequently: true }),
             kind: 'none', name: '', fresh: false, still: false, stillSrc: null, stream: null, objectUrl: null, rvfc: 0,
             gain: null, abuf: null, asrc: null, aStartCtx: 0, aStartPos: 0, audioToken: 0, lastSync: 0 };
});

function fitRect(w, h) {
    // the card's 752x480 raster is the whole 4:3 picture: a 4:3 source fills it, a 16:9 one is letterboxed, a narrower one
    // pillarboxed; an NTSC raster of its own (480 lines, 640 to 768 wide: a framestore, a DV file) is the picture itself
    if ((h === 480 || h === 486) && w >= 640 && w <= 768) return [0, 0, PW, PH];
    const a = w / h, raster = 4 / 3;
    if (a >= raster) { const dh = Math.round(PH * raster / a); return [0, (PH - dh) >> 1, PW, dh]; }
    const dw = Math.round(PW * a / raster); return [(PW - dw) >> 1, 0, dw, PH];
}
function feedInput(i, force) {
    const inp = inputs[i];
    if (!inp.fresh && !force) return;
    inp.fresh = false;
    const ctx = inp.ctx;
    ctx.fillStyle = '#000'; ctx.fillRect(0, 0, PW, PH);
    let src = null, w = 0, h = 0;
    if (inp.still && inp.stillSrc) { src = inp.stillSrc; w = src.naturalWidth || src.width; h = src.naturalHeight || src.height; }
    else if (!inp.still && inp.kind !== 'none' && inp.video.readyState >= 2) { src = inp.video; w = inp.video.videoWidth; h = inp.video.videoHeight; }
    if (src && w && h) { const r = fitRect(w, h); ctx.drawImage(src, r[0], r[1], r[2], r[3]); }
    const d = ctx.getImageData(0, 0, PW, PH).data;
    M.HEAPU8.set(d, M._we_input(i));
}
function feedInputs() {
    const main = M._we_get(WG.MAIN), prev = M._we_get(WG.PREV);
    for (let i = 0; i < 4; i++) if (i + 1 === main || i + 1 === prev) feedInput(i, false);
}
function markFresh(i) {
    const inp = inputs[i];
    inp.fresh = true;
    if (inp.video.requestVideoFrameCallback && inp.kind !== 'none' && !inp.still) inp.rvfc = inp.video.requestVideoFrameCallback(() => markFresh(i));
}
function wantsPlay(inp) { return !inp.still && (inp.kind === 'clip' || inp.kind === 'file' || inp.kind === 'camera'); }
function stopInput(i) {
    const inp = inputs[i];
    stopSound(inp); inp.abuf = null; inp.audioToken++;
    if (inp.stream) { inp.stream.getTracks().forEach(t => t.stop()); inp.stream = null; }
    if (inp.objectUrl) { URL.revokeObjectURL(inp.objectUrl); inp.objectUrl = null; }
    if (inp.rvfc && inp.video.cancelVideoFrameCallback) inp.video.cancelVideoFrameCallback(inp.rvfc);
    inp.rvfc = 0;
    inp.video.pause();
    inp.video.removeAttribute('src'); inp.video.srcObject = null; inp.video.load();
    inp.still = false; inp.stillSrc = null; inp.tile.classList.remove('still', 'stalled'); inp.img.removeAttribute('src');
    inp.kind = 'none'; inp.name = ''; inp.nameEl.textContent = '';
    feedInput(i, true);
}
function playVideo(i) {
    const inp = inputs[i], v = inp.video;
    v.muted = true;
    v.loop = inp.kind === 'clip' || inp.kind === 'file';
    const p = v.play();
    if (p && p.catch) p.catch(e => console.warn('input ' + (i + 1) + ': ' + e.message + ' (any tap starts it)'));
    if (!v.requestVideoFrameCallback) { const tickFresh = () => { if (inp.kind !== 'none' && !inp.still) { inp.fresh = true; setTimeout(tickFresh, 1000 / 30); } }; tickFresh(); }
    else markFresh(i);
}
function showStill(inp, src) { inp.still = true; inp.stillSrc = src; inp.tile.classList.add('still'); }
async function setSource(i, spec) {
    const inp = inputs[i];
    stopInput(i);
    inp.kind = spec.kind; inp.name = spec.name || '';
    const token = inp.audioToken;
    try {
        if (spec.kind === 'clip') {
            inp.video.src = spec.url; playVideo(i);
            loadSound(inp, token, () => fetchBytes(spec.audio || spec.url).then(u8 => u8.buffer));
        } else if (spec.kind === 'camera') {
            const stream = await navigator.mediaDevices.getUserMedia({ video: { facingMode: spec.facing, width: { ideal: 640 }, height: { ideal: 480 } }, audio: false });
            inp.stream = stream; inp.video.srcObject = stream; inp.name = spec.facing === 'user' ? 'Camera (front)' : 'Camera'; playVideo(i);
        } else if (spec.kind === 'file') {
            inp.objectUrl = URL.createObjectURL(spec.file); inp.name = spec.file.name;
            if (spec.file.type.startsWith('image/')) {
                await new Promise((ok, bad) => { inp.img.onload = ok; inp.img.onerror = () => bad(new Error('cannot read the picture')); inp.img.src = inp.objectUrl; });
                showStill(inp, inp.img); feedInput(i, true);
            } else {
                inp.video.src = inp.objectUrl; playVideo(i);
                if (spec.file.size < 400e6) loadSound(inp, token, () => spec.file.arrayBuffer());
            }
        } else if (spec.kind === 'fs') {           // a Toaster framestore as a still picture
            const u8 = await framestoreBytes(spec.fs);
            const pic = inflated(u8, (p, n) => M._we_fs_decode(p, n));
            if (!pic) throw new Error(spec.fs.label + ' is not a framestore');
            const c = document.createElement('canvas'); c.width = PW; c.height = PH;
            c.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(M.HEAPU8.buffer, pic, PW * PH * 4).slice(), PW, PH), 0, 0);
            inp.name = spec.fs.label; showStill(inp, c);
            const blob = await new Promise(ok => c.toBlob(ok));
            if (blob && inp.stillSrc === c) { inp.objectUrl = URL.createObjectURL(blob); inp.img.src = inp.objectUrl; }
            feedInput(i, true);
        } else if (spec.kind === 'image') {        // a picture by URL (the test hook)
            inp.name = spec.name || spec.url;
            await new Promise((ok, bad) => { inp.img.onload = ok; inp.img.onerror = () => bad(new Error('cannot read ' + spec.url)); inp.img.src = spec.url; });
            showStill(inp, inp.img); feedInput(i, true);
        }
    } catch (e) {
        inp.kind = 'none'; inp.name = ''; status2('Input ' + (i + 1) + ': ' + e.message);
    }
    inp.nameEl.textContent = inp.name;
    updateTiles();
}

// ---------------------------------------------------------------- the framestores (assets/index.json), fetched when first used
const fsCache = new Map();
async function framestoreBytes(f) {
    let u8 = fsCache.get(f.name);
    if (!u8) { u8 = await fetchBytes('assets/' + f.file + '?h=' + f.sha); fsCache.set(f.name, u8); }
    return u8;
}
async function loadBank(bank, f) {
    try {
        const u8 = await framestoreBytes(f);
        const r = inflated(u8, (p, n) => withCString(f.label || f.name, s => M._we_fs_load(bank, p, n, s)));
        if (r) throw new Error('not a framestore');
    } catch (e) { status2('DV' + (bank + 1) + ': ' + f.name + ': ' + e.message); }
    afterAction();
}

// ---------------------------------------------------------------- sound: each input through a gain that follows Program
function initAudio() {
    if (audio || TEST) return;
    try {
        audio = new (window.AudioContext || window.webkitAudioContext)();
        for (const inp of inputs) { inp.gain = audio.createGain(); inp.gain.gain.value = 0; inp.gain.connect(audio.destination); }
    } catch (e) { console.warn('no Web Audio: ' + e.message); audio = null; }
}
// iOS plays Web Audio as "ambient" sound, which the ring/silent switch mutes. A page that says it plays media is heard
// with the switch on silent: newer Safari has navigator.audioSession for that; older ones switch the page's audio session
// to playback when an <audio> element plays (not muted), so a looping silent one is started from the first tap.
let silentLoop = null;
function silentWavUrl() {
    const n = 4000, b = new DataView(new ArrayBuffer(44 + n * 2)), w = (o, s) => { for (let i = 0; i < s.length; i++) b.setUint8(o + i, s.charCodeAt(i)); };
    w(0, 'RIFF'); b.setUint32(4, 36 + n * 2, true); w(8, 'WAVEfmt '); b.setUint32(16, 16, true); b.setUint16(20, 1, true); b.setUint16(22, 1, true);
    b.setUint32(24, 8000, true); b.setUint32(28, 16000, true); b.setUint16(32, 2, true); b.setUint16(34, 16, true); w(36, 'data'); b.setUint32(40, n * 2, true);
    return URL.createObjectURL(new Blob([b.buffer], { type: 'audio/wav' }));
}
function playbackSession() {
    try { if (navigator.audioSession) { navigator.audioSession.type = 'playback'; return; } } catch (_) {}
    if (silentLoop || TEST) return;
    try {
        silentLoop = new Audio(silentWavUrl()); silentLoop.loop = true; silentLoop.setAttribute('playsinline', '');
        const p = silentLoop.play(); if (p && p.catch) p.catch(() => { silentLoop = null; });   // not allowed yet: the next tap tries again
    } catch (_) { silentLoop = null; }
}
function resumeAudio() {
    playbackSession();
    if (audio && audio.state !== 'running') audio.resume().catch(() => {});   // 'suspended', or 'interrupted' after a call or the lock screen
}
async function loadSound(inp, token, getBuffer) {
    if (!audio) return;
    try {
        const ab = await getBuffer();
        if (token !== inp.audioToken) return;
        const buf = await new Promise((ok, bad) => audio.decodeAudioData(ab, ok, bad));
        if (token !== inp.audioToken) return;
        inp.abuf = buf;
    } catch (e) { console.warn('input ' + (inp.n + 1) + ': no sound (' + (e && e.message || e) + ')'); }
}
function stopSound(inp) { if (inp.asrc) { try { inp.asrc.stop(); } catch (_) {} inp.asrc.disconnect(); inp.asrc = null; } }
function startSound(inp, pos) {
    stopSound(inp);
    const s = audio.createBufferSource(); s.buffer = inp.abuf; s.loop = true; s.connect(inp.gain);
    pos = Math.max(0, Math.min(pos, inp.abuf.duration - 0.01));
    s.start(0, pos); inp.asrc = s; inp.aStartCtx = audio.currentTime; inp.aStartPos = pos;
}
// keep each input's sound where its video is: start it when the video plays, stop it when it stalls, and jump it back
// into step when the two drift apart (a loop of the video, a seek, a stall)
function syncSound(now) {
    if (!audio) return;
    for (const inp of inputs) {
        const v = inp.video, play = inp.abuf && wantsPlay(inp) && !v.paused && v.readyState >= 3 && audio.state === 'running';
        if (!play) { stopSound(inp); continue; }
        if (!inp.asrc) { startSound(inp, v.currentTime); inp.lastSync = now; continue; }
        if (now - inp.lastSync < 250) continue;
        inp.lastSync = now;
        const dur = inp.abuf.duration;
        const pos = (inp.aStartPos + audio.currentTime - inp.aStartCtx) % dur;
        let d = Math.abs(pos - v.currentTime); d = Math.min(d, dur - d);
        if (d > 0.12) startSound(inp, v.currentTime);
    }
}
function updateGains() {
    if (!audio) return;
    const t = audio.currentTime;
    for (const inp of inputs) inp.gain.gain.setTargetAtTime(soundOn ? M._we_gain(inp.n) : 0, t, 0.03);
}
// any tap on the page starts what should be playing (a phone may refuse until it sees one)
function kickPlayback() {
    resumeAudio();
    for (const inp of inputs) if (wantsPlay(inp) && inp.video.paused) { const p = inp.video.play(); if (p && p.catch) p.catch(() => {}); }
}
// a touch counts as the user's gesture (which unlocks sound) only when it ends, not on pointerdown: listen to both ends
document.addEventListener('pointerdown', kickPlayback, { capture: true });
document.addEventListener('touchend', kickPlayback, { capture: true });
document.addEventListener('click', kickPlayback, { capture: true });
function updateStalled() {
    for (const inp of inputs) inp.tile.classList.toggle('stalled', wantsPlay(inp) && inp.video.paused);
}

// ---------------------------------------------------------------- the panel and the outputs
const panelCanvas = $('#panel'), panelCtx = panelCanvas.getContext('2d');
const programCtx = $('#program').getContext('2d'), previewCtx = $('#preview').getContext('2d');
function drawPanel() {
    const p = M._we_panel();
    panelCtx.putImageData(new ImageData(new Uint8ClampedArray(M.HEAPU8.buffer, p, CROP_W * CROP_H * 4), CROP_W, CROP_H), 0, 0);
}
function showOutputs() {
    programCtx.putImageData(new ImageData(new Uint8ClampedArray(M.HEAPU8.buffer, M._we_program(), PW * PH * 4), PW, PH), 0, 0);
    previewCtx.putImageData(new ImageData(new Uint8ClampedArray(M.HEAPU8.buffer, M._we_preview(), PW * PH * 4), PW, PH), 0, 0);
}
function panelPoint(e) {
    const r = panelCanvas.getBoundingClientRect();
    const cx = (e.clientX - r.left) * CROP_W / r.width, cy = (e.clientY - r.top) * CROP_H / r.height;
    const x = CROP_X + cx, y = (CROP_Y + cy) * PANEL_H / PANEL_TV_H;
    return { x: Math.round(x), y: Math.round(y), yf: y };
}
let drag = null, press = null, pressTimer = 0;
function pageG() { if (M._we_get(WG.PAGES) > 6) { M._we_set_page(6); buzz(); } }
function buzz() { if (navigator.vibrate) navigator.vibrate(15); }

// ---------------------------------------------------------------- tips, as the Windows shell gives them
// A mouse: the tip floats beside the pointer after a short rest. A finger: it shows above the finger while it is down,
// like the iPhone keyboard's key preview; lifting does what the tap does, sliding off the control cancels it.
const TIP_DELAY_MS = 400, TOUCH_TIP_MS = 120;
let tipsOn = true;
try { tipsOn = localStorage.getItem('nt-tips') !== 'off'; } catch (_) {}
const tipEl = $('#tip');
let tipTimer = 0, tipKey = '';
// the 2.0 screen's controls this version leaves inactive (panel.c's dead list, in the web's words)
const DEAD_TIPS = [
    'PROJECT: the Toaster 2.0’s project and setup button. Here it opens the help.',
    'TOASTERPAINT: started ToasterPaint, the Toaster’s paint program. Not part of NT-Toaster.',
    'CHROMAFX: started ChromaFX, the colour-processing effects. Not part of NT-Toaster.',
    'CG: started ToasterCG, the character generator. Not part of NT-Toaster.',
    '3D: started LightWave 3D. Not part of NT-Toaster.',
    null, null,                                   // the effect name box and the direction arrow belong to the tabs
];
function busName(b) { return b <= 4 ? 'Input ' + b : b === 5 ? 'DV1' : b === 6 ? 'DV2' : 'BKG'; }
function cellTip(k) {
    const idx = M._we_get(WG.PAGE) * 32 + k;
    if (idx >= cellCodes.length) return '';
    const code = cellCodes[idx], label = cstr(M._we_cell_label(idx)).trim(), c = manifest && manifest.cells[code];
    if (!label && !c) return '';
    let s = code + '   ' + (label || '(empty)');
    if (!c) return s + '\nno recording yet';
    const speeds = c.speeds.split('').map(sp => sp + ' ' + (c.fields[sp] / 59.94).toFixed(1) + ' s').join(', ');
    s += '\nrecorded at ' + speeds;
    if (c.default_speed) s += '\nits own speed: ' + c.default_speed;
    s += '\n' + (M._we_get(WG.SEL) === idx ? 'Tap again (or AUTO) to run it.' : 'Tap to choose it, tap again to run it.');
    return s;
}
function fsHolds(bank) { const n = cstr(M._we_fs_name(bank)); return n ? '. It holds ' + n : ''; }
function panelTip(x, y) {
    const raw = M._we_hit_raw(x, y), rk = raw & 255, ra = raw >> 8;
    if (rk === PHK.DEAD && DEAD_TIPS[ra]) return DEAD_TIPS[ra];
    if (rk === PHK.BUSO) return busName(ra) + ' on the Overlay bus: the luminance key. Not in the web version; the Windows NT-Toaster has it.';
    if (rk === PHK.KEY || rk === PHK.CLIP) return 'The luminance key’s ' + (rk === PHK.KEY ? 'black / white switch' : 'clip level') + '. Not in the web version; the Windows NT-Toaster has it.';
    if (rk === PHK.FSLOAD || rk === PHK.FSSAVE) return 'Framestore ' + (rk === PHK.FSLOAD ? 'load' : 'save') + '. Here: long-press DV1 or DV2 (right-click on a PC) to load a framestore into it.';
    const h = M._we_hit(x, y), kind = h & 255, arg = h >> 8;
    const mouse = !touchNow;
    switch (kind) {
    case PHK.CELL: return cellTip(arg);
    case PHK.TAB: return 'Effects page ' + String.fromCharCode(65 + arg) + (mouse ? ' (PgUp / PgDn)' : '') +
        (arg === 5 ? (mouse ? '.  Ctrl-click: page G, the wipes made for NewTek’s 40th.' : '.  Long press: page G, the wipes made for NewTek’s 40th.') : '');
    case PHK.BUSP: case PHK.BUSV: {
        const prog = kind === PHK.BUSP, row = prog ? 'Program' : 'Preview';
        if (arg === 7) return 'BKG: the background matte on ' + row + (mouse ? ' (key ' + (prog ? 'B' : 'N') + ')' : '');
        if (arg >= 5) return 'DV' + (arg - 4) + ', framestore bank ' + (arg - 4) + ', on ' + row + (mouse ? ' (key ' + (prog ? arg : 'TY'[arg - 5]) + ')' : '') + fsHolds(arg - 5) +
            '.  ' + (mouse ? 'Right-click' : 'Long press') + ': load a framestore into it.';
        return 'Input ' + arg + ' on ' + row + (mouse ? ' (key ' + (prog ? arg : 'QWER'[arg - 1]) + ')' : '');
    }
    case PHK.TAKE: return 'TAKE: cut Preview to Program' + (mouse ? ' (Enter)' : '');
    case PHK.AUTO: return 'AUTO: run the selected effect' + (mouse ? ' (Space)' : '') + '. On a holding effect, AUTO again takes it off.';
    case PHK.SPD: return ['Slow', 'Medium', 'Fast'][arg] + ' speed' + (mouse ? ' (key ' + 'SMF'[arg] + ')' : '');
    case PHK.TBAR: return 'T-bar: drag to run the effect by hand. Let go at the bottom to finish, at the top to cancel.';
    case PHK.FREEZE: return M._we_get(WG.FROZEN) && M._we_get(WG.MAIN) === 5 ? 'FREEZE is on: Program shows the frozen picture in DV1. Tap to put the old source back.'
                                                                              : 'FREEZE: grab the Program picture into DV1 and show it' + (mouse ? ' (key Z)' : '') + '.';
    }
    return '';
}
function placeTip(cx, cy, above) {
    const r = tipEl.getBoundingClientRect(), W = window.innerWidth, H = window.innerHeight, m = 6;
    let x, y;
    if (above) { x = cx - r.width / 2; y = cy - r.height - 48; if (y < m) y = cy + 36; }   // over the finger, or under it near the top
    else { x = cx + 14; y = cy + 20; if (x + r.width > W - m) x = cx - r.width - 10; if (y + r.height > H - m) y = cy - r.height - 12; }
    tipEl.style.left = Math.max(m, Math.min(x, W - r.width - m)) + 'px';
    tipEl.style.top = Math.max(m, Math.min(y, H - r.height - m)) + 'px';
}
function showTip(text, cx, cy, above) {
    if (!text || !tipsOn) { hideTip(); return; }
    if (tipEl.textContent !== text) tipEl.textContent = text;
    tipEl.hidden = false; placeTip(cx, cy, above);
}
function hideTip() { clearTimeout(tipTimer); tipTimer = 0; tipEl.hidden = true; tipKey = ''; }
// a mouse resting over something with a tip: `key` names the control, so moving within it does not restart the wait
function hoverTip(key, textFn, e) {
    if (!tipsOn || e.pointerType !== 'mouse') return;
    if (key === tipKey) { if (!tipEl.hidden) placeTip(e.clientX, e.clientY, false); return; }
    const wasShown = !tipEl.hidden;
    hideTip(); tipKey = key;
    if (!key) return;
    const cx = e.clientX, cy = e.clientY;
    if (wasShown) showTip(textFn(), cx, cy, false);                  // already reading tips: the next one at once
    else tipTimer = setTimeout(() => showTip(textFn(), cx, cy, false), TIP_DELAY_MS);
}
let touchNow = false;
function controlKey(pt) { const h = M._we_hit(pt.x, pt.y), r = M._we_hit_raw(pt.x, pt.y); return h + ':' + r; }

panelCanvas.addEventListener('pointerdown', e => {
    if (!M) return;
    e.preventDefault();
    touchNow = e.pointerType !== 'mouse';
    hideTip();
    const pt = panelPoint(e), h = M._we_hit(pt.x, pt.y), kind = h & 255, arg = h >> 8;
    if (kind === PHK.TBAR) {
        if (M._we_get(WG.RUNNING)) return;
        drag = { id: e.pointerId }; panelCanvas.setPointerCapture(e.pointerId); M._we_tbar_down(pt.yf);
        return;
    }
    press = { x: pt.x, y: pt.y, kind, arg, id: e.pointerId, key: controlKey(pt) };
    if (touchNow) { const cx = e.clientX, cy = e.clientY; tipTimer = setTimeout(() => { if (press) showTip(panelTip(pt.x, pt.y), cx, cy, true); }, TOUCH_TIP_MS); }
    clearTimeout(pressTimer);
    if (kind === PHK.TAB && arg === 5) pressTimer = setTimeout(() => { press = null; hideTip(); pageG(); }, LONG_PRESS_MS);
    if (kind === PHK.TAB && arg === 5 && e.ctrlKey) { press = null; clearTimeout(pressTimer); pageG(); }
    if ((kind === PHK.BUSP || kind === PHK.BUSV) && (arg === 5 || arg === 6)) {
        if (e.button === 2) { press = null; openBankSheet(arg - 5); return; }
        pressTimer = setTimeout(() => { press = null; hideTip(); buzz(); openBankSheet(arg - 5); }, LONG_PRESS_MS);
    }
});
panelCanvas.addEventListener('pointermove', e => {
    if (!M) return;
    if (drag && e.pointerId === drag.id) { M._we_tbar_move(panelPoint(e).yf); return; }
    const pt = panelPoint(e);
    if (press && e.pointerId === press.id) {
        if (press.kind !== PHK.NONE && controlKey(pt) !== press.key) { press = null; clearTimeout(pressTimer); hideTip(); }   // slid off: no tap
        return;
    }
    if (e.pointerType === 'mouse' && !e.buttons) hoverTip(controlKey(pt), () => panelTip(pt.x, pt.y), e);
});
panelCanvas.addEventListener('pointerleave', e => { if (e.pointerType === 'mouse') hideTip(); });
function panelUp(e) {
    if (touchNow) hideTip();
    if (drag && e.pointerId === drag.id) { drag = null; M._we_tbar_up(); try { panelCanvas.releasePointerCapture(e.pointerId); } catch (_) {} return; }
    clearTimeout(pressTimer);
    if (press && e.pointerId === press.id) {
        const p = press; press = null;
        if (p.kind === PHK.DEAD) { hideTip(); $('#helpbox').hidden = false; return; }      // PROJECT, the disk with the "?": the help
        M._we_tap(p.x, p.y); afterAction();
        if (!touchNow && !tipEl.hidden) { const pt = panelPoint(e); showTip(panelTip(pt.x, pt.y), e.clientX, e.clientY, false); }   // the tip follows what the click changed
    }
}
panelCanvas.addEventListener('pointerup', panelUp);
panelCanvas.addEventListener('pointercancel', e => { press = null; clearTimeout(pressTimer); panelUp(e); });
panelCanvas.addEventListener('contextmenu', e => e.preventDefault());

// tips on the tiles and the monitors (a mouse only: on a phone a tile's tap and long press already do enough)
function tileTip(i) {
    const inp = inputs[i], main = M._we_get(WG.MAIN), prev = M._we_get(WG.PREV);
    let s = 'Input ' + (i + 1) + ': ' + (inp.name || 'nothing (black)');
    if (inp.kind === 'fs') s += ', a Toaster framestore';
    else if (inp.kind === 'clip') s += ', a clip';
    else if (inp.kind === 'camera') s += ', the camera';
    if (main === i + 1) s += '\nOn Program.'; else if (prev === i + 1) s += '\nOn Preview: click again to TAKE it.'; else s += '\nClick: put it on Preview.';
    s += '\nRight-click or ⋯: choose a source. Drop a video or picture on it.';
    return s;
}
for (const inp of inputs) {
    inp.tile.addEventListener('pointermove', e => { if (!e.buttons) hoverTip('tile' + inp.n, () => tileTip(inp.n), e); });
    inp.tile.addEventListener('pointerleave', hideTip);
    inp.tile.addEventListener('pointerdown', hideTip);
}
const MON_TIPS = { program: 'Program, the card’s output: what goes to air. Sound follows it (SOUND, or key A).',
                   preview: 'Preview, the card’s other output: what TAKE or AUTO brings to Program next.' };
for (const id of ['program', 'preview']) {
    const c = $('#' + id);
    c.addEventListener('pointermove', e => hoverTip('mon' + id, () => MON_TIPS[id], e));
    c.addEventListener('pointerleave', hideTip);
}
function setTips(on) {
    tipsOn = on; if (!on) hideTip();
    $('#tips').classList.toggle('off', !on);
    try { localStorage.setItem('nt-tips', on ? 'on' : 'off'); } catch (_) {}
}

// ---------------------------------------------------------------- the tiles
let tilePress = null, tileTimer = 0;
function tapTile(i) {
    if (M._we_get(WG.BUSY)) return;
    if (M._we_get(WG.PREV) === i + 1) M._we_take(); else M._we_set_bus(1, i + 1);
    afterAction();
}
for (const inp of inputs) {
    inp.tile.addEventListener('pointerdown', e => {
        if (e.target.classList.contains('src')) return;
        e.preventDefault();
        tilePress = { n: inp.n, id: e.pointerId };
        clearTimeout(tileTimer);
        tileTimer = setTimeout(() => { tilePress = null; buzz(); openSheet(inp.n); }, LONG_PRESS_MS);
    });
    const up = e => { clearTimeout(tileTimer); if (tilePress && tilePress.id === e.pointerId) { const n = tilePress.n; tilePress = null; tapTile(n); } };
    inp.tile.addEventListener('pointerup', up);
    inp.tile.addEventListener('pointercancel', () => { clearTimeout(tileTimer); tilePress = null; });
    inp.tile.addEventListener('contextmenu', e => { e.preventDefault(); openSheet(inp.n); });
    inp.tile.querySelector('.src').addEventListener('click', e => { e.stopPropagation(); openSheet(inp.n); });
    inp.tile.addEventListener('dragover', e => { e.preventDefault(); });
    inp.tile.addEventListener('drop', e => { e.preventDefault(); const f = e.dataTransfer.files && e.dataTransfer.files[0]; if (f) setSource(inp.n, { kind: 'file', file: f }); });
}
function updateTiles() {
    const main = M._we_get(WG.MAIN), prev = M._we_get(WG.PREV);
    for (const inp of inputs) {
        inp.tile.classList.toggle('on-program', main === inp.n + 1);
        inp.tile.classList.toggle('on-preview', prev === inp.n + 1);
    }
}

// the source sheet
let sheetFor = -1;
function sheetHeading(list, text) { const h = document.createElement('div'); h.className = 'sheethead'; h.textContent = text; list.appendChild(h); }
function openBankSheet(bank) {
    sheetFor = -1;
    $('#sheettitle').textContent = 'Load a framestore into DV' + (bank + 1);
    const list = $('#sheetlist'); list.innerHTML = '';
    const cur = cstr(M._we_fs_name(bank));
    for (const f of (assets && assets.framestores) || []) {
        const b = document.createElement('button'); b.textContent = f.label || f.name;
        if (cur === (f.label || f.name)) b.classList.add('current');
        b.addEventListener('click', () => { closeSheet(); loadBank(bank, f); });
        list.appendChild(b);
    }
    $('#sheet').hidden = false;
}
function openSheet(i) {
    sheetFor = i;
    $('#sheettitle').textContent = 'Input ' + (i + 1);
    const list = $('#sheetlist'); list.innerHTML = '';
    const add = (text, spec, current) => { const b = document.createElement('button'); b.textContent = text; if (current) b.classList.add('current'); b.addEventListener('click', () => { closeSheet(); if (spec.kind === 'pick') $('#filepick').click(); else setSource(i, spec); }); list.appendChild(b); };
    const inp = inputs[i];
    if (navigator.mediaDevices && navigator.mediaDevices.getUserMedia) {
        add('Camera', { kind: 'camera', facing: 'environment' }, inp.kind === 'camera' && inp.name === 'Camera');
        add('Camera (front)', { kind: 'camera', facing: 'user' }, inp.kind === 'camera' && inp.name !== 'Camera');
    }
    add('A video or picture of yours…', { kind: 'pick' }, inp.kind === 'file');
    if (media.clips.length) sheetHeading(list, 'Clips');
    for (const c of media.clips) add(c.name, { kind: 'clip', url: c.url, audio: c.audio, name: c.name }, inp.kind === 'clip' && inp.name === c.name);
    const fss = (assets && assets.framestores) || [];
    if (fss.length) sheetHeading(list, 'Framestores');
    for (const f of fss) add(f.label || f.name, { kind: 'fs', fs: f }, inp.kind === 'fs' && inp.name === (f.label || f.name));
    add('Nothing (black)', { kind: 'none' }, inp.kind === 'none');
    $('#sheet').hidden = false;
}
function closeSheet() { $('#sheet').hidden = true; }
$('#sheet .close').addEventListener('click', closeSheet);
$('#sheet').addEventListener('click', e => { if (e.target === $('#sheet')) closeSheet(); });
$('#filepick').addEventListener('change', e => { const f = e.target.files && e.target.files[0]; if (f && sheetFor >= 0) setSource(sheetFor, { kind: 'file', file: f }); e.target.value = ''; });
$('#help').addEventListener('click', () => { $('#helpbox').hidden = false; });
$('#helpbox .close').addEventListener('click', () => { $('#helpbox').hidden = true; });
$('#helpbox').addEventListener('click', e => { if (e.target === $('#helpbox')) $('#helpbox').hidden = true; });
$('#sound').classList.add('off');
$('#tips').addEventListener('click', () => setTips(!tipsOn));
setTips(tipsOn);
$('#sound').addEventListener('click', () => { soundOn = !soundOn; $('#sound').classList.toggle('off', !soundOn); resumeAudio(); updateGains(); });

// ---------------------------------------------------------------- the effect recordings, fetched as the engine asks
const scriptCache = new Map();      // "A31.M" -> Uint8Array (most recently used last)
let cacheBytes = 0;
const inflight = new Set();
function cacheGet(key) { const v = scriptCache.get(key); if (v) { scriptCache.delete(key); scriptCache.set(key, v); } return v; }
function cachePut(key, u8) {
    scriptCache.set(key, u8); cacheBytes += u8.length;
    for (const [k, v] of scriptCache) { if (cacheBytes <= SCRIPT_CACHE_BYTES || k === key) break; scriptCache.delete(k); cacheBytes -= v.length; }
}
function scriptUrl(code, sp) {
    const c = manifest && manifest.cells[code];
    return 'scripts/' + code + '.' + sp + '.lzma' + (c && c.sha && c.sha[sp] ? '?h=' + c.sha[sp] : '');
}
async function fetchScript(cell, sp) {
    const code = cellCodes[cell], key = code + '.' + sp;
    if (inflight.has(key)) return;
    inflight.add(key);
    try {
        let u8 = cacheGet(key);
        if (!u8) { u8 = await fetchBytes(scriptUrl(code, sp)); cachePut(key, u8); }
        withBytes(u8, (p, n) => M._we_script_loaded(cell, sp.charCodeAt(0), p, n));
    } catch (e) {
        console.warn(key + ': ' + e.message);
        M._we_script_missing(cell, sp.charCodeAt(0));
    } finally { inflight.delete(key); }
    afterAction();
}
function pollNeeds() {
    for (let slot = 0; slot < 2; slot++) {
        const v = M._we_need(slot);
        if (v >= 0) fetchScript(v >> 2, 'SMF'[v & 3]);
    }
}
function needsPending() { return M._we_need(0) >= 0 || M._we_need(1) >= 0; }

// ---------------------------------------------------------------- status
function status2(s) { $('#status2').textContent = s; }
function updateStatus() {
    $('#status1').textContent = cstr(M._we_status());
    const main = M._we_get(WG.MAIN), prev = M._we_get(WG.PREV), page = M._we_get(WG.PAGE);
    status2('PROGRAM ' + BUS_NAMES[main] + ' · PREVIEW ' + BUS_NAMES[prev] + ' · page ' + String.fromCharCode(65 + page) + (M._we_get(WG.FROZEN) ? ' · FROZEN' : '') + (M._we_get(WG.HOLDING) ? ' · holding, AUTO again releases' : ''));
}
function afterAction() { pollNeeds(); updateTiles(); updateStatus(); if (M._we_panel_dirty()) drawPanel(); }

// ---------------------------------------------------------------- the clock: one engine field per 1/59.94 s
function tick(now) {
    if (!running) return;
    if (lastTick) acc += (now - lastTick) / 1000;
    lastTick = now;
    let n = Math.floor(acc * FIELD_HZ);
    if (n > 4) { n = 4; acc = 0; } else acc -= n / FIELD_HZ;
    for (let k = 0; k < n; k++) {
        feedInputs();
        if (M._we_field()) showOutputs();
    }
    if (M._we_panel_dirty()) drawPanel();
    if (n) { pollNeeds(); updateStatus(); updateGains(); syncSound(now); if ((M._we_get(WG.FIELDS) & 15) === 0) updateStalled(); }
    requestAnimationFrame(tick);
}
function start() {
    if (running) return;
    running = true; lastTick = 0; acc = 0;
    requestAnimationFrame(tick);
}
document.addEventListener('visibilitychange', () => { if (!document.hidden) { lastTick = 0; acc = 0; } });

// ---------------------------------------------------------------- keys (a keyboard, when there is one)
document.addEventListener('keydown', e => {
    if (!M || e.target.tagName === 'INPUT') return;
    const k = e.key, ctrl = e.ctrlKey || e.metaKey;
    let used = true;
    if (k >= '1' && k <= '4') M._we_set_bus(0, +k);
    else if (k === '5' || k === '6') M._we_set_bus(0, +k);
    else if ('qwer'.includes(k.toLowerCase()) && k.length === 1) M._we_set_bus(1, 'qwer'.indexOf(k.toLowerCase()) + 1);
    else if (k === 't' || k === 'T') M._we_set_bus(1, 5);
    else if (k === 'y' || k === 'Y') M._we_set_bus(1, 6);
    else if (k === 'b' || k === 'B') M._we_set_bus(0, 7);
    else if (k === 'n' || k === 'N') M._we_set_bus(1, 7);
    else if (k === 'Enter') M._we_take();
    else if (k === ' ') M._we_auto();
    else if ('smfSMF'.includes(k) && k.length === 1) M._we_set_speed(k.toUpperCase().charCodeAt(0));
    else if (k === 'z' || k === 'Z') M._we_freeze();
    else if (k === 'PageUp') M._we_set_page(M._we_get(WG.PAGE) - 1);
    else if (k === 'PageDown') M._we_set_page(ctrl ? 6 : M._we_get(WG.PAGE) + 1);
    else if (k === 'a' || k === 'A') $('#sound').click();
    else if (k === 'F1') $('#help').click();
    else if (k === 'Escape') { closeSheet(); $('#helpbox').hidden = true; hideTip(); }
    else used = false;
    if (used) { e.preventDefault(); afterAction(); }
});

// ---------------------------------------------------------------- the test hook (?test): the engine driven by hand
function fnv(u8) { let h = 0x811c9dc5; for (let i = 0; i < u8.length; i++) { h ^= u8[i]; h = Math.imul(h, 0x01000193) >>> 0; } return h >>> 0; }
Object.assign(NT, {
    module: () => M,
    step(n) { let frames = 0; for (let k = 0; k < (n || 1); k++) if (M._we_field()) { frames++; showOutputs(); } return frames; },
    field() { const d = M._we_field(); if (d) showOutputs(); return d; },
    setInputImage(n, url, name) { return setSource(n, { kind: 'image', url, name }); },
    select(code) { M._we_select_cell(cellCodes.indexOf(code)); afterAction(); },
    auto() { M._we_auto(); afterAction(); }, take() { M._we_take(); afterAction(); },
    bus(which, src) { M._we_set_bus(which, src); afterAction(); }, speed(c) { M._we_set_speed(c.charCodeAt(0)); afterAction(); },
    page(p) { M._we_set_page(p); afterAction(); }, freeze() { M._we_freeze(); afterAction(); },
    tbar(what, y) { if (what === 'down') M._we_tbar_down(y); else if (what === 'move') M._we_tbar_move(y); else M._we_tbar_up(); afterAction(); },
    tap(x, y) { const k = M._we_tap(x, y); afterAction(); return k; }, hit(x, y) { return M._we_hit(x, y); }, tip(x, y) { return panelTip(x, y); },
    get(what) { return M._we_get(WG[what]); }, status() { return cstr(M._we_status()); },
    programHash() { return fnv(new Uint8Array(M.HEAPU8.buffer, M._we_program(), PW * PH * 4)); },
    inputHash(n) { return fnv(new Uint8Array(M.HEAPU8.buffer, M._we_input(n), PW * PH * 4)); },
    inputPixel(n, x, y) { const p = M._we_input(n) + (y * PW + x) * 4; return Array.from(M.HEAPU8.subarray(p, p + 4)); },
    previewHash() { return fnv(new Uint8Array(M.HEAPU8.buffer, M._we_preview(), PW * PH * 4)); },
    panelHash() { return fnv(new Uint8Array(M.HEAPU8.buffer, M._we_panel(), CROP_W * CROP_H * 4)); },
    drawPanel, cells: () => cellCodes,
    soundState() { return inputs.map(inp => ({ decoded: !!inp.abuf, playing: !!inp.asrc, ctx: audio ? audio.state : 'none' })); },
    async ready() { for (let i = 0; i < 600; i++) { pollNeeds(); if (!needsPending() && inflight.size === 0) return true; await new Promise(r => setTimeout(r, 50)); } return false; },
});

// ---------------------------------------------------------------- start
async function main() {
    const prog = $('#progress');
    const say = s => { prog.textContent = s; };
    try {
        say('Loading the engine…');
        M = await createNT();
        if (!M._we_init()) throw new Error('the engine did not start');
        say('Loading the Switcher…');
        assets = await fetchJSON('assets/index.json');
        const [skin, grid, man, med] = await Promise.all([
            fetchBytes('assets/' + assets.skin.file + '?h=' + assets.skin.sha), fetchBytes('assets/' + assets.grid.file + '?h=' + assets.grid.sha),
            fetchJSON('scripts/index.json'), fetchJSON('media/index.json', true)]);
        manifest = man; if (med && med.clips) media = med;
        inflated(skin, (p, n) => M._we_load_skin(p, n));
        const ncells = inflated(grid, (p, n) => M._we_load_grid(p, n));
        cellCodes = []; for (let k = 0; k < ncells; k++) cellCodes.push(cstr(M._we_cell_code(k)));
        for (let k = 0; k < ncells; k++) {
            const c = manifest.cells[cellCodes[k]];
            if (!c) continue;
            const bits = (c.speeds.includes('S') ? 1 : 0) | (c.speeds.includes('M') ? 2 : 0) | (c.speeds.includes('F') ? 4 : 0);
            M._we_set_cell_info(k, bits, (c.default_speed || 'M').charCodeAt(0), c.fields.S || 0, c.fields.M || 0, c.fields.F || 0);
        }
        say('Loading the framestores…');
        for (const f of assets.framestores || []) {
            if (f.bank !== 0 && f.bank !== 1) continue;           // the rest load when chosen
            try { const z = await framestoreBytes(f); inflated(z, (p, n) => withCString(f.label || f.name, s => M._we_fs_load(f.bank, p, n, s))); }
            catch (e) { console.warn(f.name + ': ' + e.message); }
        }
        if (location.hash.toUpperCase() === '#G') M._we_set_page(6);
        for (let i = 0; i < 4; i++) feedInput(i, true);
        NT.step(1);
        drawPanel(); showOutputs(); updateTiles(); updateStatus();
        if (TEST) { $('#splash').hidden = true; NT.loaded = true; return; }
        say('Ready.');
        const b = $('#start'); b.disabled = false;
        b.addEventListener('click', () => {
            initAudio(); resumeAudio();
            $('#splash').hidden = true;
            // what the inputs show at start: media/index.json's "start" (a clip by name or a framestore by label), else the first four clips
            const fss = (assets && assets.framestores) || [];
            const plan = media.start || media.clips.slice(0, 4).map(c => ({ clip: c.name }));
            plan.slice(0, 4).forEach((s, i) => {
                const c = s && s.clip && media.clips.find(x => x.name === s.clip), f = s && s.fs && fss.find(x => (x.label || x.name) === s.fs);
                if (c) setSource(i, { kind: 'clip', url: c.url, audio: c.audio, name: c.name });
                else if (f) setSource(i, { kind: 'fs', fs: f });
            });
            start();
        }, { once: true });
    } catch (e) {
        say('Could not start: ' + e.message + (location.protocol === 'file:' ? ' (open the page over http, not from a file)' : ''));
        console.error(e);
    }
}
main();
