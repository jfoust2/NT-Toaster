#!/bin/bash
# Package the built app for sending: mac/build/NT-Toaster.dmg with the app, a link to /Applications,
# Read Me.txt and the licence. Run mac/build.sh first.
#   LEGACY=1 mac/package.sh   the El Capitan edition instead: build-legacy/NT-Toaster-ElCapitan.dmg
# The image is HFS+, which every Mac OS X since 10.5 can open (an APFS image would not open on El Capitan).
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
if [ -n "$LEGACY" ]; then b=$here/build-legacy; name=NT-Toaster-ElCapitan; else b=$here/build; name=NT-Toaster; fi
stage=$b/dmg; dmg=$b/$name.dmg
[ -d "$b/NT-Toaster.app" ] || { echo "build the app first: ${LEGACY:+LEGACY=1 }mac/build.sh"; exit 1; }
rm -rf "$stage" "$dmg"; mkdir -p "$stage"
cp -R "$b/NT-Toaster.app" "$stage/"
ln -s /Applications "$stage/Applications"
if [ -n "$LEGACY" ]; then      # the requirement line of the read-me, for this edition (the file has CRLF line ends)
    perl -pe 's/^Needs macOS 14 \(Sonoma\) or later.*?(\r?)\n/This edition is for older Intel Macs: Mac OS X 10.11 El Capitan to macOS 13 Ventura.$1\nOn macOS 14 or later, use the regular NT-Toaster.$1\n/' \
        "$here/ReadMe.txt" > "$stage/Read Me.txt"
    grep -q "This edition" "$stage/Read Me.txt" || { echo "ReadMe.txt: the requirement line was not found"; exit 1; }
else
    cp "$here/ReadMe.txt" "$stage/Read Me.txt"
fi
cp "$root/COPYING" "$stage/COPYING.txt"
hdiutil create -quiet -volname NT-Toaster -fs HFS+ -srcfolder "$stage" -format UDZO "$dmg"
rm -rf "$stage"
ls -lh "$dmg"
