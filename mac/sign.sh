#!/bin/bash
# Sign NT-Toaster.app with your Developer ID, package it, and have Apple notarize the .dmg, so it opens on any Mac
# without the "unidentified developer" step. Run in Terminal on the Mac (not over ssh: the keychain must be unlocked),
# after mac/build.sh.
#   mac/sign.sh            uses the "Developer ID Application" certificate in the keychain and the notarytool
#                          profile "nt-notary" (made once with: xcrun notarytool store-credentials nt-notary ...)
set -e
here=$(cd "$(dirname "$0")" && pwd); b=$here/build; app=$b/NT-Toaster.app
PROFILE=${NOTARY_PROFILE:-nt-notary}
[ -d "$app" ] || { echo "build the app first: mac/build.sh"; exit 1; }
id=$(security find-identity -v -p codesigning | sed -n 's/.*"\(Developer ID Application: .*\)"/\1/p' | head -1)
[ -n "$id" ] || { echo "No Developer ID Application certificate in the keychain (Xcode > Settings > Accounts > Manage Certificates)."; exit 1; }
echo "Signing with: $id"
# the hardened runtime and a secure timestamp are what notarization requires
codesign --force --options runtime --timestamp --sign "$id" "$app"
codesign --verify --strict --verbose=2 "$app"
bash "$here/package.sh"
dmg=$b/NT-Toaster.dmg
codesign --force --timestamp --sign "$id" "$dmg"
echo "Sending to Apple for notarization (usually a few minutes)..."
xcrun notarytool submit "$dmg" --keychain-profile "$PROFILE" --wait
xcrun stapler staple "$dmg"
spctl --assess --type open --context context:primary-signature --verbose "$dmg"
echo "Done: $dmg is signed, notarized and stapled."
