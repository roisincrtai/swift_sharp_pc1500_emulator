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
if [ -d share/rom ]; then
    mkdir -p "$resources/rom"
    rsync -a --checksum --delete "share/rom/" "$resources/rom/"
fi

# Updating resources can invalidate the Xcode build's ad-hoc signature.
if ! codesign --verify --deep --strict "$app" 2>/dev/null; then
    codesign --force --sign - "$app"
    codesign --verify --deep --strict "$app"
fi

echo "Packaged $app"
