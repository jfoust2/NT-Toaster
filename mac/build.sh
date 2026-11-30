#!/bin/bash
# Build NT-Toaster.app for the Mac, universal (Apple Silicon and Intel; Apple clang, Command Line Tools are enough).
#   [ARCHS="arm64"] mac/build.sh [DIST]   ARCHS: the architectures to build (default both)
#   DIST: the web version's built dist/ folder (default ../web/dist), copied into the app
#   LEGACY=1 mac/build.sh   the legacy app instead, into build-legacy/: Intel only, Mac OS X 10.11 El Capitan and later,
#                           built on such a Mac with its own Xcode (8 on 10.11), since today's Xcode cannot target 10.11
# -ffp-contract=off keeps the engine's floating point identical to the Windows build (MSVC /fp:strict); without it,
# clang fuses multiply-adds and some DVEs come out a little different.
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
dist=${1:-$root/web/dist}
if [ -n "$LEGACY" ]; then out=$here/build-legacy; ARCHS=${ARCHS:-x86_64}; MINOS=10.11; FW_UTI=; WARN=-Wpartial-availability   # any API newer than 10.11
else out=$here/build; ARCHS=${ARCHS:-arm64 x86_64}; MINOS=14.0; FW_UTI="-framework UniformTypeIdentifiers"; WARN=; fi
app=$out/NT-Toaster.app; obj=$out/obj
mkdir -p "$obj" "$app/Contents/MacOS" "$app/Contents/Resources"
L=$root/libtoastercard
CFLAGS="$(for a in $ARCHS; do printf -- "-arch %s " $a; done)-O2 -ffp-contract=off -Wall -Wno-unused-function -mmacosx-version-min=$MINOS"
for c in $L/tc_card.c $L/tc_composite.c $L/tc_dve.c $L/tc_framestore.c $L/tc_fsfile.c $L/tc_fx.c $L/tc_lines.c $L/tc_regs.c \
         $root/shell/panel.c $root/web/engine/web_engine.c $root/libtoastercard/lzma/LzmaDec.c; do
    clang -std=c11 $CFLAGS -c "$c" -o "$obj/$(basename "${c%.c}").o"
done
clang -fobjc-arc $CFLAGS $WARN -c "$here/main.m" -o "$obj/main.o"
clang $CFLAGS -o "$app/Contents/MacOS/NT-Toaster" "$obj"/*.o \
    -framework Cocoa -framework AVFoundation -framework CoreMedia -framework CoreVideo -framework QuartzCore \
    -framework Accelerate -framework ImageIO $FW_UTI -lm
cp "$here/Info.plist" "$app/Contents/"
if [ -n "$LEGACY" ]; then      # no asset catalog in the legacy app: the .icns alone, and the older minimum system
    /usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $MINOS" -c "Delete :CFBundleIconName" "$app/Contents/Info.plist"
fi
# the icon: icon/NT-Toaster.icon (Icon Composer) compiled to Assets.car for macOS 26 and later, plus NT-Toaster.icns,
# which actool renders from it for earlier systems; without Xcode's actool, the .icns comes from icon/NT-Toaster.png
if [ -z "$LEGACY" ] && xcrun --find actool >/dev/null 2>&1; then
    xcrun actool "$here/icon/NT-Toaster.icon" --compile "$app/Contents/Resources" --platform macosx --minimum-deployment-target 14.0 \
        --app-icon NT-Toaster --output-partial-info-plist "$obj/icon.plist" --output-format human-readable-text > "$obj/actool.log" 2>&1 \
        || { cat "$obj/actool.log"; exit 1; }
else
    set_=$obj/NT-Toaster.iconset; rm -rf "$set_"; mkdir -p "$set_"
    for s in 16 32 128 256 512; do
        sips -z $s $s "$here/icon/NT-Toaster.png" --out "$set_/icon_${s}x${s}.png" >/dev/null
        sips -z $((s * 2)) $((s * 2)) "$here/icon/NT-Toaster.png" --out "$set_/icon_${s}x${s}@2x.png" >/dev/null
    done
    iconutil -c icns "$set_" -o "$app/Contents/Resources/NT-Toaster.icns"
fi
# the data: the effect recordings, the Switcher screen and grid, the framestores, the demo clips (not the web page itself)
mkdir -p "$app/Contents/Resources/dist"
for d in assets scripts media; do rsync -a --delete "$dist/$d/" "$app/Contents/Resources/dist/$d/"; done
codesign --force --sign - "$app" 2>/dev/null || true
echo "built $app"
