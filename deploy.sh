#!/bin/sh
set -eu

cd "$(dirname "$0")"
app="$PWD/build/unsigned/Release/PC1500Emulator.app"
resources="$app/Contents/Resources"

if [ ! -x "$app/Contents/MacOS/PC1500Emulator" ]; then
    echo "Release app missing. Run ./build.sh first." >&2
    exit 1
fi

mkdir -p "$resources/examples"
rsync -a --checksum --delete "share/examples/" "$resources/examples/"
rm -rf "$resources/rom"

# Updating resources can invalidate the Xcode build's ad-hoc signature.
if ! codesign --verify --deep --strict "$app" 2>/dev/null ||
   [ "$(codesign -d --entitlements - --xml "$app" 2>/dev/null |
        plutil -extract 'com\.apple\.security\.app-sandbox' raw -o - - 2>/dev/null)" != true ]; then
    codesign --force --sign - --entitlements src/ui/PC1500Emulator.entitlements "$app"
    codesign --verify --deep --strict "$app"
fi

echo "Packaged $app"
