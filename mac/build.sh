#!/bin/bash
# Build NT-Toaster.app for the Mac (arm64, Apple clang; Command Line Tools are enough).
#   mac/build.sh [DIST]    DIST: the web version's built dist/ folder (default ../web/dist), copied into the app
# -ffp-contract=off keeps the engine's floating point identical to the Windows build (MSVC /fp:strict); without it,
# clang fuses multiply-adds and some DVEs come out a little different.
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
dist=${1:-$root/web/dist}
out=$here/build; app=$out/NT-Toaster.app; obj=$out/obj
mkdir -p "$obj" "$app/Contents/MacOS" "$app/Contents/Resources"
L=$root/libtoastercard
CFLAGS="-O2 -ffp-contract=off -Wall -Wno-unused-function -mmacosx-version-min=14.0"
for c in $L/tc_card.c $L/tc_composite.c $L/tc_dve.c $L/tc_framestore.c $L/tc_fsfile.c $L/tc_fx.c $L/tc_lines.c $L/tc_regs.c \
         $root/shell/panel.c $root/web/engine/web_engine.c $root/web/engine/lzma/LzmaDec.c; do
    clang -std=c11 $CFLAGS -c "$c" -o "$obj/$(basename "${c%.c}").o"
done
clang -fobjc-arc $CFLAGS -c "$here/main.m" -o "$obj/main.o"
clang $CFLAGS -o "$app/Contents/MacOS/NT-Toaster" "$obj"/*.o \
    -framework Cocoa -framework AVFoundation -framework CoreMedia -framework CoreVideo -framework QuartzCore \
    -framework Accelerate -framework UniformTypeIdentifiers -lm
cp "$here/Info.plist" "$app/Contents/"
[ -f "$here/NT-Toaster.icns" ] && cp "$here/NT-Toaster.icns" "$app/Contents/Resources/"
# the data: the effect recordings, the Switcher screen and grid, the framestores, the demo clips (not the web page itself)
mkdir -p "$app/Contents/Resources/dist"
for d in assets scripts media; do rsync -a --delete "$dist/$d/" "$app/Contents/Resources/dist/$d/"; done
codesign --force --sign - "$app" 2>/dev/null || true
echo "built $app"
