#!/bin/sh
set -eu

cd "$(dirname "$0")"
cmake --preset macos
xcodebuild -project build/artifacts/PC1500Emulator.xcodeproj \
    -scheme ALL_BUILD -configuration Release -destination 'generic/platform=macOS' \
    -derivedDataPath "$PWD/build/derived-data" "$@" build
./deploy.sh
