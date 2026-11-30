// SPDX-License-Identifier: GPL-3.0-or-later
// NT-Toaster for the Mac: the web version's engine (web/engine/web_engine.c over libtoastercard and shell/panel.c)
// in an AppKit window. The Switcher screen, Preview and Program, four inputs (clips through AVFoundation, or
// framestores as stills), the effect recordings from the web build's dist/ folder, which the app carries inside it.
#import <Cocoa/Cocoa.h>
#import <AVFoundation/AVFoundation.h>
#import <Accelerate/Accelerate.h>
#import <QuartzCore/QuartzCore.h>
/* The legacy build (build.sh with LEGACY=1: Intel, Mac OS X 10.11 to macOS 13, built with an old Xcode) uses the older
   equivalents of what came in later systems: a timer for the screen clock, file types by name in the open panel. */
#if __MAC_OS_X_VERSION_MIN_REQUIRED < 140000
#define NT_LEGACY 1
#else
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#endif
#ifndef MAC_OS_X_VERSION_10_13
#define NSControlStateValueOn NSOnState
#define NSControlStateValueOff NSOffState
#endif
#include <ctype.h>
#include "../shell/panel.h"

/* web_engine.c */
typedef uint32_t tc_rgba;
int we_init(void);
int we_load_skin(const unsigned char *data, size_t len);
int we_load_grid(const unsigned char *data, size_t len);
const char *we_cell_code(int k);
const char *we_cell_label(int k);
void we_set_cell_info(int k, int speeds, int defspeed, int fs, int fm, int ff);
void we_select_cell(int idx);
void we_set_page(int p);
void we_take(void);
void we_auto(void);
void we_set_bus(int which, int source);
void we_set_speed(int s);
void we_freeze(void);
void we_tbar_down(double y);
void we_tbar_move(double y);
void we_tbar_up(void);
int we_fs_load(int bank, const unsigned char *data, size_t len, const char *name);
const char *we_fs_name(int bank);
const tc_rgba *we_fs_decode(const unsigned char *data, size_t len);
int we_field(void);
int we_need(int slot);
int we_script_loaded(int cell, int speed, const uint8_t *data, size_t len);
void we_script_missing(int cell, int speed);
int we_panel_dirty(void);
const uint8_t *we_panel(void);
int we_hit(int x, int y);
int we_hit_raw(int x, int y);
int we_tap(int x, int y);
tc_rgba *we_input(int n);
const tc_rgba *we_program(void);
const tc_rgba *we_preview(void);
float we_gain(int n);
const char *we_status(void);
int we_get(int what);
int we_inflate(const uint8_t *data, size_t len);
const uint8_t *we_inflated(void);
enum { WG_MAIN, WG_PREV, WG_PAGE, WG_SEL, WG_SPEED, WG_RUNNING, WG_FROZEN, WG_HOLDING, WG_LOADING, WG_FIELDS, WG_FRAMES, WG_PAGES,
       WG_TBAR_MILLI, WG_DRAGGING, WG_BUSY, WG_PROGRESS_MILLI };

#define PW 752
#define PH 480
#define CROP_X 30
#define CROP_Y 30
#define CROP_W 662
#define CROP_H 510
static const double FIELD_HZ = 59.94;

/* The window at scale 1: the panel on the left, Program over Preview on the right, the four inputs underneath,
   a status line at the bottom. Everything scales with the window. */
#define GAP 8.0
#define MON_H 251.0
#define MON_W (MON_H * 4 / 3)
#define BASE_W (GAP + CROP_W + GAP + MON_W + GAP)
#define TILE_W ((BASE_W - 5 * GAP) / 4)
#define TILE_H (TILE_W * 3 / 4)
#define STATUS_H 40.0
#define BASE_H (GAP + CROP_H + GAP + TILE_H + STATUS_H)

static NSString *g_dist;
static NSString *distPath(NSString *rel) { return [g_dist stringByAppendingPathComponent:rel]; }
static NSData *distData(NSString *rel) { return [NSData dataWithContentsOfFile:distPath(rel)]; }
static id distJSON(NSString *rel) { NSData *d = distData(rel); return d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil; }
/* A zlib-packed asset, unpacked by the engine: the bytes stay at we_inflated() until the next call. */
static int inflateAsset(NSString *rel) { NSData *d = distData(rel); return d ? we_inflate(d.bytes, d.length) : -1; }

/* ------------------------------------------------------------------ the inputs */
typedef struct { int x, y, w, h; } rect_t;
/* Where a source picture goes in the 752x480 raster, as the web page places it: an NTSC raster of its own fills it,
   anything else keeps its shape at the 4:3 TV aspect, letterboxed or pillarboxed. */
static rect_t fitRect(int w, int h) {
    if ((h == 480 || h == 486) && w >= 640 && w <= 768) return (rect_t){ 0, 0, PW, PH };
    double a = (double)w / h, raster = 4.0 / 3;
    if (a >= raster) { int dh = (int)lround(PH * raster / a); return (rect_t){ 0, (PH - dh) >> 1, PW, dh }; }
    int dw = (int)lround(PW * a / raster); return (rect_t){ (PW - dw) >> 1, 0, dw, PH };
}

@interface Input : NSObject
@property int n;
@property (copy) NSString *name;
@property (strong) AVPlayer *player;
@property (strong) AVPlayerItemVideoOutput *output;
@property (strong) id endObserver;
@end
@implementation Input {
    rect_t _fit; uint8_t *_tmp; size_t _tmpSize;
    BOOL _sized;                    /* the output delivers frames at the fitted size already (the decoder scales) */
}
- (void)blank { tc_rgba *p = we_input(self.n); for (size_t i = 0; i < (size_t)PW * PH; i++) p[i] = 0xFF000000u; _fit = (rect_t){ 0, 0, 0, 0 }; }
- (void)stop {
    if (self.endObserver) [[NSNotificationCenter defaultCenter] removeObserver:self.endObserver];
    [self.player pause]; self.player = nil; self.output = nil; self.endObserver = nil;
}
- (void)showClip:(NSString *)file name:(NSString *)name {
    [self stop]; [self blank]; self.name = name; _sized = NO;
    NSDictionary *attrs = @{ (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) };
    AVPlayerItem *item = [AVPlayerItem playerItemWithURL:[NSURL fileURLWithPath:file]];
    self.output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:attrs];
    [item addOutput:self.output];
    self.player = [AVPlayer playerWithPlayerItem:item];
    self.player.actionAtItemEnd = AVPlayerActionAtItemEndNone;
    self.player.volume = 0;
    __weak AVPlayer *pl = self.player;
    self.endObserver = [[NSNotificationCenter defaultCenter] addObserverForName:AVPlayerItemDidPlayToEndTimeNotification object:item
        queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *note) { [pl seekToTime:kCMTimeZero]; [pl play]; }];
    [self.player play];
}
- (BOOL)showFramestore:(NSString *)rel name:(NSString *)name {
    int n = inflateAsset(rel);
    const tc_rgba *pic = n > 0 ? we_fs_decode(we_inflated(), (size_t)n) : NULL;
    if (!pic) return NO;
    [self stop]; self.name = name;
    memcpy(we_input(self.n), pic, (size_t)PW * PH * 4);
    return YES;
}
/* The clip's newest frame into the engine's input picture; YES when there was one. */
- (BOOL)feed {
    if (!self.output) return NO;
    CMTime t = [self.output itemTimeForHostTime:CACurrentMediaTime()];
    if (![self.output hasNewPixelBufferForItemTime:t]) return NO;
    CVPixelBufferRef pb = [self.output copyPixelBufferForItemTime:t itemTimeForDisplay:NULL];
    if (!pb) return NO;
    CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    int w = (int)CVPixelBufferGetWidth(pb), h = (int)CVPixelBufferGetHeight(pb);
    rect_t r = fitRect(w, h);
    if (_sized && (w != _fit.w || h != _fit.h)) r = _fit;         /* a frame of the old size still on its way */
    else if (r.x != _fit.x || r.y != _fit.y || r.w != _fit.w || r.h != _fit.h) { [self blank]; _fit = r; }
    size_t need = (size_t)r.w * r.h * 4;
    if (need > _tmpSize) { free(_tmp); _tmp = malloc(need); _tmpSize = need; }
    vImage_Buffer src = { CVPixelBufferGetBaseAddress(pb), (vImagePixelCount)h, (vImagePixelCount)w, CVPixelBufferGetBytesPerRow(pb) };
    vImage_Buffer tmp = { _tmp, (vImagePixelCount)r.h, (vImagePixelCount)r.w, (size_t)r.w * 4 };
    vImage_Buffer dst = { (uint8_t *)(we_input(self.n) + (size_t)r.y * PW + r.x), (vImagePixelCount)r.h, (vImagePixelCount)r.w, PW * 4 };
    static const uint8_t bgra_to_rgba[4] = { 2, 1, 0, 3 };
    if (w == r.w && h == r.h) vImagePermuteChannels_ARGB8888(&src, &dst, bgra_to_rgba, kvImageNoFlags);
    else {
        vImageScale_ARGB8888(&src, &tmp, NULL, kvImageHighQualityResampling);
        vImagePermuteChannels_ARGB8888(&tmp, &dst, bgra_to_rgba, kvImageNoFlags);
    }
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    CVPixelBufferRelease(pb);
    if (!_sized && (w != r.w || h != r.h)) {   /* from now on the decoder delivers the fitted size: no scaling here */
        NSDictionary *attrs = @{ (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                 (id)kCVPixelBufferWidthKey: @(r.w), (id)kCVPixelBufferHeightKey: @(r.h) };
        AVPlayerItemVideoOutput *o = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:attrs];
        AVPlayerItem *item = self.player.currentItem;
        [item addOutput:o]; [item removeOutput:self.output]; self.output = o;
    }
    _sized = YES;
    return YES;
}
- (void)dealloc { [self stop]; free(_tmp); }
@end

/* ------------------------------------------------------------------ the window's one view */
static CGImageRef imageOf(const void *px, int w, int h) {
    CFDataRef d = CFDataCreate(NULL, px, (CFIndex)w * h * 4);
    CGDataProviderRef p = CGDataProviderCreateWithCFData(d);
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGImageRef im = CGImageCreate(w, h, 8, 32, (size_t)w * 4, cs, kCGImageAlphaNoneSkipLast | kCGBitmapByteOrderDefault, p, NULL, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(cs); CGDataProviderRelease(p); CFRelease(d);
    return im;
}
static void replaceImage(CGImageRef *slot, CGImageRef im) { if (*slot) CGImageRelease(*slot); *slot = im; }

@interface SwitcherView : NSView
@property (strong) NSArray<Input *> *inputs;
@property (strong) NSArray *clips, *framestores;
@property BOOL soundOn;
@end
@implementation SwitcherView {
    CGImageRef _panel, _program, _preview, _tiles[4];
    BOOL _outputsNew;
    id _link;                       /* CADisplayLink, or in the legacy build an NSTimer */
    double _last, _acc;
    BOOL _dragging; int _pressKind, _pressX, _pressY, _pressKey; BOOL _pressing;
    NSTrackingArea *_track;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }

- (void)start {
#ifdef NT_LEGACY
    _link = [NSTimer timerWithTimeInterval:1.0 / 120 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    [[NSRunLoop mainRunLoop] addTimer:_link forMode:NSRunLoopCommonModes];
#else
    _link = [self displayLinkWithTarget:self selector:@selector(tick:)];
    [_link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
#endif
}
/* One engine field per 1/59.94 s of real time, as the web page runs it; up to eight in one tick to catch up. */
- (void)tick:(id)link {
    double now = CACurrentMediaTime();
    if (_last > 0) _acc += now - _last;
    _last = now;
    int n = (int)floor(_acc * FIELD_HZ);
    if (n > 8) { n = 8; _acc = 0; } else _acc -= n / FIELD_HZ;    /* a late tick catches up, a stall is let go */
    BOOL fed = NO;
    for (Input *in in self.inputs) fed |= [in feed];
    if (fed) for (int i = 0; i < 4; i++) replaceImage(&_tiles[i], NULL);
    for (int k = 0; k < n; k++) if (we_field()) _outputsNew = YES;
    if (n) { [self pollNeeds]; [self syncSound]; }
    if (_outputsNew || fed || we_panel_dirty()) self.needsDisplay = YES;   /* a new picture (every other field), not every field */
}
/* The recordings the engine asks for, read from dist/scripts. */
- (void)pollNeeds {
    for (int slot = 0; slot < 2; slot++) {
        int v = we_need(slot);
        if (v < 0) continue;
        int cell = v / 4, sp = "SMF"[v % 4];
        NSData *d = distData([NSString stringWithFormat:@"scripts/%s.%c.lzma", we_cell_code(cell), sp]);
        if (!d || !we_script_loaded(cell, sp, d.bytes, d.length)) we_script_missing(cell, sp);
    }
}
- (void)syncSound { for (Input *in in self.inputs) in.player.volume = self.soundOn ? we_gain(in.n) : 0; }

/* ---- layout, in window points */
- (CGFloat)scale { return MIN(self.bounds.size.width / BASE_W, self.bounds.size.height / BASE_H); }
- (NSPoint)origin { CGFloat s = self.scale; return NSMakePoint((self.bounds.size.width - BASE_W * s) / 2, (self.bounds.size.height - BASE_H * s) / 2); }
- (NSRect)base:(NSRect)r { CGFloat s = self.scale; NSPoint o = self.origin; return NSMakeRect(o.x + r.origin.x * s, o.y + r.origin.y * s, r.size.width * s, r.size.height * s); }
- (NSRect)panelRect { return [self base:NSMakeRect(GAP, GAP, CROP_W, CROP_H)]; }
- (NSRect)programRect { return [self base:NSMakeRect(GAP + CROP_W + GAP, GAP, MON_W, MON_H)]; }
- (NSRect)previewRect { return [self base:NSMakeRect(GAP + CROP_W + GAP, GAP + CROP_H - MON_H, MON_W, MON_H)]; }
- (NSRect)tileRect:(int)i { return [self base:NSMakeRect(GAP + i * (TILE_W + GAP), GAP + CROP_H + GAP, TILE_W, TILE_H)]; }
- (NSRect)statusRect { return [self base:NSMakeRect(GAP, GAP + CROP_H + GAP + TILE_H + 4, BASE_W - 2 * GAP, STATUS_H - 8)]; }

- (void)drawImage:(CGImageRef)im in:(NSRect)r ctx:(CGContextRef)c {
    CGContextSaveGState(c);
    CGContextTranslateCTM(c, r.origin.x, r.origin.y + r.size.height); CGContextScaleCTM(c, 1, -1);   // the view is flipped
    CGContextDrawImage(c, CGRectMake(0, 0, r.size.width, r.size.height), im);
    CGContextRestoreGState(c);
}
- (void)frame:(NSRect)r color:(NSColor *)col width:(CGFloat)w {
    [col setStroke]; NSBezierPath *b = [NSBezierPath bezierPathWithRect:NSInsetRect(r, -w / 2, -w / 2)]; b.lineWidth = w; [b stroke];
}
- (void)label:(NSString *)s in:(NSRect)r size:(CGFloat)size color:(NSColor *)col {
    NSDictionary *a = @{ NSFontAttributeName: [NSFont systemFontOfSize:size], NSForegroundColorAttributeName: col };
    [s drawWithRect:r options:NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingTruncatesLastVisibleLine attributes:a context:nil];
}
- (void)drawRect:(NSRect)dirty {
    CGContextRef c = NSGraphicsContext.currentContext.CGContext;
    [[NSColor colorWithWhite:0.11 alpha:1] setFill]; NSRectFill(self.bounds);
    CGFloat s = self.scale;
    if (we_panel_dirty() || !_panel) replaceImage(&_panel, imageOf(we_panel(), CROP_W, CROP_H));
    if (_outputsNew || !_program) { replaceImage(&_program, imageOf(we_program(), PW, PH)); replaceImage(&_preview, imageOf(we_preview(), PW, PH)); _outputsNew = NO; }
#ifdef NT_LEGACY
    CGContextSetInterpolationQuality(c, fabs(s - round(s)) < 0.01 ? kCGInterpolationNone : kCGInterpolationLow);
#else
    CGContextSetInterpolationQuality(c, fabs(s - round(s)) < 0.01 ? kCGInterpolationNone : kCGInterpolationHigh);
#endif
    [self drawImage:_panel in:self.panelRect ctx:c];
#ifdef NT_LEGACY
    CGContextSetInterpolationQuality(c, kCGInterpolationLow);      /* a 2008 Mac draws in software: the cheap filter */
#else
    CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
#endif
    [self drawImage:_preview in:self.previewRect ctx:c];
    [self drawImage:_program in:self.programRect ctx:c];
    NSColor *grey = [NSColor colorWithWhite:0.33 alpha:1], *red = [NSColor colorWithRed:0.86 green:0.16 blue:0.12 alpha:1], *green = [NSColor colorWithRed:0.15 green:0.75 blue:0.25 alpha:1];
    [self frame:self.previewRect color:green width:2]; [self frame:self.programRect color:red width:2];
    CGFloat ls = MAX(9, 11 * s);
    [self label:@"PREVIEW" in:NSOffsetRect(NSInsetRect(self.previewRect, 6, 4), 0, 0) size:ls color:[green colorWithAlphaComponent:0.9]];
    [self label:@"PROGRAM" in:NSInsetRect(self.programRect, 6, 4) size:ls color:[red colorWithAlphaComponent:0.9]];
    int mainBus = we_get(WG_MAIN), prevBus = we_get(WG_PREV);
    for (int i = 0; i < 4; i++) {
        NSRect r = [self tileRect:i];
        if (!_tiles[i]) _tiles[i] = imageOf(we_input(i), PW, PH);
        [self drawImage:_tiles[i] in:r ctx:c];
        [self frame:r color:mainBus == i + 1 ? red : prevBus == i + 1 ? green : grey width:mainBus == i + 1 || prevBus == i + 1 ? 3 : 1.5];
        NSString *name = [NSString stringWithFormat:@"%d  %@", i + 1, self.inputs[i].name ?: @"(nothing)"];
        NSRect lr = NSMakeRect(r.origin.x, NSMaxY(r) - ls * 1.9, r.size.width, ls * 1.9);
        [[NSColor colorWithWhite:0 alpha:0.55] setFill]; NSRectFillUsingOperation(lr, NSCompositingOperationSourceOver);
        [self label:name in:NSInsetRect(lr, 6, ls * 0.35) size:ls color:NSColor.whiteColor];
    }
    static const char *bus[] = { "", "input 1", "input 2", "input 3", "input 4", "DV1", "DV2", "background" };
    NSString *line2 = [NSString stringWithFormat:@"PROGRAM %s · PREVIEW %s · page %c%s%s%s   DV1 %s · DV2 %s", bus[mainBus & 7], bus[prevBus & 7], 'A' + we_get(WG_PAGE),
        we_get(WG_FROZEN) ? " · FROZEN" : "", we_get(WG_HOLDING) ? " · holding, AUTO again releases" : "", self.soundOn ? "" : " · sound off",
        we_fs_name(0), we_fs_name(1)];
    NSRect sr = self.statusRect;
    [self label:[NSString stringWithFormat:@"%s\n%@", we_status(), line2] in:sr size:ls color:[NSColor colorWithWhite:0.8 alpha:1]];
}

/* ---- the mouse. A panel point is in the Switcher's own 716x484 space, as the engine wants it. */
- (BOOL)panelPoint:(NSEvent *)e x:(int *)x y:(int *)y yf:(double *)yf {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; NSRect r = self.panelRect;
    double cx = (p.x - r.origin.x) * CROP_W / r.size.width, cy = (p.y - r.origin.y) * CROP_H / r.size.height;
    double fx = CROP_X + cx, fy = (CROP_Y + cy) * PANEL_H / PANEL_TV_H;
    *x = (int)lround(fx); *y = (int)lround(fy); if (yf) *yf = fy;
    return NSPointInRect(p, r);
}
- (int)tileAt:(NSEvent *)e { NSPoint p = [self convertPoint:e.locationInWindow fromView:nil]; for (int i = 0; i < 4; i++) if (NSPointInRect(p, [self tileRect:i])) return i; return -1; }
- (void)mouseDown:(NSEvent *)e {
    int x, y; double yf;
    BOOL ctrl = (e.modifierFlags & NSEventModifierFlagControl) != 0;
    if ([self panelPoint:e x:&x y:&y yf:&yf]) {
        int h = we_hit(x, y), kind = h & 255, arg = h >> 8;
        if (ctrl) { [self panelMenu:kind arg:arg event:e]; return; }
        if (kind == PH_TBAR) { if (!we_get(WG_RUNNING)) { _dragging = YES; we_tbar_down(yf); [self changed]; } return; }
        _pressing = YES; _pressKind = kind; _pressX = x; _pressY = y; _pressKey = h ^ (we_hit_raw(x, y) << 12);
        return;
    }
    int t = [self tileAt:e];
    if (t >= 0) {
        if (ctrl) { [self tileMenu:t event:e]; return; }
        if (we_get(WG_PREV) == t + 1) we_take(); else we_set_bus(1, t + 1);
        [self changed];
    }
}
- (void)mouseDragged:(NSEvent *)e {
    int x, y; double yf; [self panelPoint:e x:&x y:&y yf:&yf];
    if (_dragging) { we_tbar_move(yf); [self changed]; return; }
    if (_pressing && (we_hit(x, y) ^ (we_hit_raw(x, y) << 12)) != _pressKey) _pressing = NO;     // slid off the control: no press
}
- (void)mouseUp:(NSEvent *)e {
    if (_dragging) { _dragging = NO; we_tbar_up(); [self changed]; return; }
    if (!_pressing) return;
    _pressing = NO;
    we_tap(_pressX, _pressY); [self changed];
}
- (void)rightMouseDown:(NSEvent *)e {
    int x, y;
    if ([self panelPoint:e x:&x y:&y yf:NULL]) { int h = we_hit(x, y); [self panelMenu:h & 255 arg:h >> 8 event:e]; return; }
    int t = [self tileAt:e]; if (t >= 0) [self tileMenu:t event:e];
}
- (void)changed { [self pollNeeds]; self.needsDisplay = YES; }

/* ---- menus: a source for an input; a framestore for DV1/DV2; page G from the F tab */
- (void)tileMenu:(int)t event:(NSEvent *)e {
    NSMenu *m = [[NSMenu alloc] initWithTitle:@""];
    [m addItemWithTitle:[NSString stringWithFormat:@"Input %d shows:", t + 1] action:nil keyEquivalent:@""].enabled = NO;
    for (NSDictionary *c in self.clips) {
        NSMenuItem *it = [m addItemWithTitle:c[@"name"] action:@selector(chooseSource:) keyEquivalent:@""];
        it.target = self; it.representedObject = @{ @"n": @(t), @"clip": c };
    }
    [m addItem:NSMenuItem.separatorItem];
    for (NSDictionary *f in self.framestores) {
        NSMenuItem *it = [m addItemWithTitle:[@"Framestore " stringByAppendingString:f[@"label"] ?: f[@"name"]] action:@selector(chooseSource:) keyEquivalent:@""];
        it.target = self; it.representedObject = @{ @"n": @(t), @"fs": f };
    }
    [m addItem:NSMenuItem.separatorItem];
    NSMenuItem *open = [m addItemWithTitle:@"A movie file…" action:@selector(chooseFile:) keyEquivalent:@""]; open.target = self; open.tag = t;
    [NSMenu popUpContextMenu:m withEvent:e forView:self];
}
- (void)chooseSource:(NSMenuItem *)it {
    NSDictionary *o = it.representedObject; Input *in = self.inputs[[o[@"n"] intValue]];
    if (o[@"clip"]) [in showClip:distPath([o[@"clip"][@"url"] componentsSeparatedByString:@"?"][0]) name:o[@"clip"][@"name"]];
    else [in showFramestore:[@"assets/" stringByAppendingString:o[@"fs"][@"file"]] name:o[@"fs"][@"label"] ?: o[@"fs"][@"name"]];
    [self changedInputs];
}
- (void)chooseFile:(NSMenuItem *)it {
    NSOpenPanel *p = [NSOpenPanel openPanel];
#ifdef NT_LEGACY
    p.allowedFileTypes = @[ @"public.movie" ];
#else
    p.allowedContentTypes = @[ UTTypeMovie ];
#endif
    Input *in = self.inputs[it.tag];
    [p beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r != NSModalResponseOK) return;
        [in showClip:p.URL.path name:p.URL.lastPathComponent]; [self changedInputs];
    }];
}
- (void)changedInputs { for (int i = 0; i < 4; i++) replaceImage(&_tiles[i], NULL); self.needsDisplay = YES; }
- (void)panelMenu:(int)kind arg:(int)arg event:(NSEvent *)e {
    if (kind == PH_TAB && arg == 5) { if (we_get(WG_PAGES) > 6) we_set_page(6); [self changed]; return; }
    if ((kind == PH_BUSP || kind == PH_BUSV) && (arg == 5 || arg == 6)) {
        NSMenu *m = [[NSMenu alloc] initWithTitle:@""];
        [m addItemWithTitle:[NSString stringWithFormat:@"Load into DV%d:", arg - 4] action:nil keyEquivalent:@""].enabled = NO;
        for (NSDictionary *f in self.framestores) {
            NSMenuItem *it = [m addItemWithTitle:f[@"label"] ?: f[@"name"] action:@selector(chooseBank:) keyEquivalent:@""];
            it.target = self; it.representedObject = @{ @"bank": @(arg - 5), @"fs": f };
        }
        [NSMenu popUpContextMenu:m withEvent:e forView:self];
    }
}
- (void)chooseBank:(NSMenuItem *)it {
    NSDictionary *o = it.representedObject, *f = o[@"fs"];
    int n = inflateAsset([@"assets/" stringByAppendingString:f[@"file"]]);
    if (n > 0) we_fs_load([o[@"bank"] intValue], we_inflated(), (size_t)n, [f[@"label"] ?: f[@"name"] UTF8String]);
    [self changed];
}

/* ---- the keys, as the Windows shell and the web page have them */
- (void)keyDown:(NSEvent *)e {
    NSString *ch = e.charactersIgnoringModifiers; unichar k = ch.length ? [ch characterAtIndex:0] : 0;
    BOOL ctrl = (e.modifierFlags & NSEventModifierFlagControl) != 0;
    if (k >= '1' && k <= '6') we_set_bus(0, k - '0');
    else if (k == 'q' || k == 'w' || k == 'e' || k == 'r' || k == 'Q' || k == 'W' || k == 'E' || k == 'R') we_set_bus(1, (int)[@"qwer" rangeOfString:ch.lowercaseString].location + 1);
    else if (k == 't' || k == 'T') we_set_bus(1, 5);
    else if (k == 'y' || k == 'Y') we_set_bus(1, 6);
    else if (k == 'b' || k == 'B') we_set_bus(0, 7);
    else if (k == 'n' || k == 'N') we_set_bus(1, 7);
    else if (k == '\r' || k == 3) we_take();
    else if (k == ' ') we_auto();
    else if (k == 's' || k == 'm' || k == 'f' || k == 'S' || k == 'M' || k == 'F') we_set_speed(toupper(k));
    else if (k == 'z' || k == 'Z') we_freeze();
    else if (k == NSPageUpFunctionKey) we_set_page(we_get(WG_PAGE) - 1);
    else if (k == NSPageDownFunctionKey) we_set_page(ctrl ? 6 : we_get(WG_PAGE) + 1);
    else if (k == 'a' || k == 'A') self.soundOn = !self.soundOn;
    else { [super keyDown:e]; return; }
    [self changed];
}
- (IBAction)toggleSound:(id)sender { self.soundOn = !self.soundOn; self.needsDisplay = YES; }
- (BOOL)validateMenuItem:(NSMenuItem *)it { if (it.action == @selector(toggleSound:)) it.state = self.soundOn ? NSControlStateValueOn : NSControlStateValueOff; return YES; }
@end

/* ------------------------------------------------------------------ start-up */
/* The test hook: --at SECS ACTION ... runs actions at those times after start, invisibly (the window is transparent and
   takes no clicks). ACTION is cell:N (select the Nth effect), auto, take, prev:N, main:N, speed:S|M|F, freeze,
   tbar:0.5 (the bar dragged there and held), tbarup, snap:PATH (the window rendered to a PNG) or quit. */
static NSMutableArray *g_actions;
@interface App : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property (strong) NSWindow *window;
@property (strong) SwitcherView *view;
@end
@implementation App
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }
- (void)fail:(NSString *)why {
    NSAlert *a = [NSAlert new]; a.messageText = @"NT-Toaster cannot start"; a.informativeText = why; [a runModal];
    [NSApp terminate:nil];
}
- (void)applicationDidFinishLaunching:(NSNotification *)note {
    if (!we_init()) { [self fail:@"The engine did not start."]; return; }
    NSDictionary *assets = distJSON(@"assets/index.json"), *manifest = distJSON(@"scripts/index.json"), *media = distJSON(@"media/index.json");
    if (!assets || !manifest) { [self fail:[NSString stringWithFormat:@"No effect data in %@.", g_dist]]; return; }
    int n = inflateAsset([@"assets/" stringByAppendingString:assets[@"skin"][@"file"]]);
    if (n <= 0 || !we_load_skin(we_inflated(), (size_t)n)) { [self fail:@"The Switcher screen (skin20.dat) did not load."]; return; }
    n = inflateAsset([@"assets/" stringByAppendingString:assets[@"grid"][@"file"]]);
    int ncells = n > 0 ? we_load_grid(we_inflated(), (size_t)n) : 0;
    NSDictionary *cells = manifest[@"cells"];
    for (int k = 0; k < ncells; k++) {
        NSDictionary *c = cells[@(we_cell_code(k))];
        if (!c) continue;
        NSString *sp = c[@"speeds"]; NSDictionary *fl = c[@"fields"];
        int bits = ([sp containsString:@"S"] ? 1 : 0) | ([sp containsString:@"M"] ? 2 : 0) | ([sp containsString:@"F"] ? 4 : 0);
        NSString *def = [c[@"default_speed"] isKindOfClass:NSString.class] ? c[@"default_speed"] : @"M";
        we_set_cell_info(k, bits, [def characterAtIndex:0], [fl[@"S"] intValue], [fl[@"M"] intValue], [fl[@"F"] intValue]);
    }
    NSArray *fss = assets[@"framestores"] ?: @[];
    for (NSDictionary *f in fss) {
        if (![f[@"bank"] isKindOfClass:NSNumber.class]) continue;
        int b = [f[@"bank"] intValue], len = inflateAsset([@"assets/" stringByAppendingString:f[@"file"]]);
        if (len > 0) we_fs_load(b, we_inflated(), (size_t)len, [f[@"label"] ?: f[@"name"] UTF8String]);
    }

    SwitcherView *v = [[SwitcherView alloc] initWithFrame:NSMakeRect(0, 0, BASE_W, BASE_H)];
    NSMutableArray *ins = [NSMutableArray array];
    for (int i = 0; i < 4; i++) { Input *in = [Input new]; in.n = i; [in blank]; [ins addObject:in]; }
    v.inputs = ins; v.framestores = fss; v.clips = media[@"clips"] ?: @[]; v.soundOn = YES;
    // what the inputs show at start: media/index.json's "start" (a clip by name or a framestore by label), else the first four clips
    NSMutableArray *plan = [NSMutableArray array];
    if (media[@"start"]) [plan addObjectsFromArray:media[@"start"]]; else for (NSDictionary *c in v.clips) [plan addObject:@{ @"clip": c[@"name"] }];
    for (int i = 0; i < 4 && i < (int)plan.count; i++) {
        NSDictionary *s = plan[i];
        for (NSDictionary *c in v.clips) if ([c[@"name"] isEqual:s[@"clip"]]) [ins[i] showClip:distPath([c[@"url"] componentsSeparatedByString:@"?"][0]) name:c[@"name"]];
        for (NSDictionary *f in fss) if ([(f[@"label"] ?: f[@"name"]) isEqual:s[@"fs"]]) [ins[i] showFramestore:[@"assets/" stringByAppendingString:f[@"file"]] name:s[@"fs"]];
    }
    we_field();

    NSRect frame = NSMakeRect(0, 0, BASE_W, BASE_H);
    NSRect vis = NSScreen.mainScreen.visibleFrame;
    if (frame.size.width > vis.size.width || frame.size.height > vis.size.height) {
        CGFloat s = MIN(vis.size.width / BASE_W, vis.size.height / BASE_H) * 0.95; frame.size = NSMakeSize(BASE_W * s, BASE_H * s);
    }
    self.window = [[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                                backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"NT-Toaster";
    self.window.contentAspectRatio = NSMakeSize(BASE_W, BASE_H);
    self.window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    self.window.contentView = v; self.view = v;
    [self.window center]; [self.window setFrameAutosaveName:@"NT-Toaster"];
    if (g_actions.count) { self.window.alphaValue = 0; self.window.ignoresMouseEvents = YES; [self.window orderFront:nil]; [self runActions]; }
    else { [self.window makeKeyAndOrderFront:nil]; [self.window makeFirstResponder:v];
#ifdef NT_LEGACY
        [NSApp activateIgnoringOtherApps:YES];
#else
        [NSApp activate];
#endif
    }
    [v start];
}
- (void)runActions {
    for (NSArray *a in g_actions) {
        double at = [a[0] doubleValue]; NSString *act = a[1];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(at * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ [self act:act]; });
    }
}
- (void)act:(NSString *)act {
    NSRange c = [act rangeOfString:@":"];
    NSString *verb = c.location == NSNotFound ? act : [act substringToIndex:c.location], *arg = c.location == NSNotFound ? @"" : [act substringFromIndex:c.location + 1];
    if ([verb isEqual:@"cell"]) we_select_cell(arg.intValue);
    else if ([verb isEqual:@"auto"]) we_auto();
    else if ([verb isEqual:@"take"]) we_take();
    else if ([verb isEqual:@"prev"]) we_set_bus(1, arg.intValue);
    else if ([verb isEqual:@"main"]) we_set_bus(0, arg.intValue);
    else if ([verb isEqual:@"speed"]) we_set_speed([arg characterAtIndex:0]);
    else if ([verb isEqual:@"freeze"]) we_freeze();
    else if ([verb isEqual:@"tbar"]) {   /* the row where the bar stands at that position */
        double best = 0, err = 9; for (double y = 0; y < PANEL_H; y += 0.25) { double e = fabs(panel_tbar_from_y(0, y) - arg.doubleValue); if (e < err) { err = e; best = y; } }
        we_tbar_down(best); }
    else if ([verb isEqual:@"tbarup"]) we_tbar_up();
    else if ([verb isEqual:@"snap"]) {
        NSView *v = self.view; NSBitmapImageRep *rep = [v bitmapImageRepForCachingDisplayInRect:v.bounds];
        [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
        [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:arg atomically:YES];
        printf("snap %s  fields %d frames %d  %s\n", arg.UTF8String, we_get(WG_FIELDS), we_get(WG_FRAMES), we_status()); fflush(stdout);
    }
    else if ([verb isEqual:@"quit"]) [NSApp terminate:nil];
    [self.view changed];
}
@end

static void buildMenus(void) {
    NSMenu *bar = [NSMenu new];
    NSMenuItem *appItem = [bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
    NSMenu *am = [[NSMenu alloc] initWithTitle:@"NT-Toaster"];
    [am addItemWithTitle:@"About NT-Toaster" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
    [am addItem:NSMenuItem.separatorItem];
    [am addItemWithTitle:@"Hide NT-Toaster" action:@selector(hide:) keyEquivalent:@"h"];
    [am addItemWithTitle:@"Quit NT-Toaster" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu = am;
    NSMenuItem *viewItem = [bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
    NSMenu *vm = [[NSMenu alloc] initWithTitle:@"View"];
    [vm addItemWithTitle:@"Sound" action:@selector(toggleSound:) keyEquivalent:@""];
    [vm addItemWithTitle:@"Enter Full Screen" action:@selector(toggleFullScreen:) keyEquivalent:@"f"].keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
    viewItem.submenu = vm;
    NSMenuItem *winItem = [bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
    NSMenu *wm = [[NSMenu alloc] initWithTitle:@"Window"];
    [wm addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [wm addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    winItem.submenu = wm; NSApp.windowsMenu = wm;
    NSApp.mainMenu = bar;
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        // The data: dist/ inside the app, or NT_TOASTER_DIST (a web build's dist/ folder) for a bare executable.
        const char *env = getenv("NT_TOASTER_DIST");
        g_dist = env ? @(env) : [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"dist"];
        g_actions = [NSMutableArray array];
        for (int i = 1; i < argc; i++)
            if (!strcmp(argv[i], "--at") && i + 2 < argc) { [g_actions addObject:@[ @(atof(argv[i + 1])), @(argv[i + 2]) ]]; i += 2; }
        NSApplication *app = NSApplication.sharedApplication;
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        buildMenus();
        App *d = [App new]; app.delegate = d;
        [app run];
    }
    return 0;
}
