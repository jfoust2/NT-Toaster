#!/bin/bash
# Package the built app for sending: mac/build/NT-Toaster.dmg with the app, a link to /Applications,
# Read Me.txt and the licence. Run mac/build.sh first.
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
b=$here/build; stage=$b/dmg
[ -d "$b/NT-Toaster.app" ] || { echo "build the app first: mac/build.sh"; exit 1; }
rm -rf "$stage" "$b/NT-Toaster.dmg"; mkdir -p "$stage"
cp -R "$b/NT-Toaster.app" "$stage/"
ln -s /Applications "$stage/Applications"
cp "$here/ReadMe.txt" "$stage/Read Me.txt"
cp "$root/COPYING" "$stage/COPYING.txt"
hdiutil create -quiet -volname NT-Toaster -srcfolder "$stage" -format UDZO "$b/NT-Toaster.dmg"
rm -rf "$stage"
ls -lh "$b/NT-Toaster.dmg"
