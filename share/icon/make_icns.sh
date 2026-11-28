#!/bin/sh
# Regenerates AppIcon.icns from app_icon.svg (requires ImageMagick + iconutil).
# The artwork is inset to 824/1024, as macOS app icons expect.
set -e
cd "$(dirname "$0")"
tmp=$(mktemp -d)
sed 's|<defs>|<defs></defs><g transform="translate(100 100) scale(0.8046875)"><defs>|; s|</svg>|</g></svg>|' app_icon.svg > "$tmp/padded.svg"
mkdir "$tmp/AppIcon.iconset"
for s in 16 32 128 256 512; do
  magick -background none -density 384 "$tmp/padded.svg" -resize ${s}x${s} "$tmp/AppIcon.iconset/icon_${s}x${s}.png"
  d=$((s * 2))
  magick -background none -density 384 "$tmp/padded.svg" -resize ${d}x${d} "$tmp/AppIcon.iconset/icon_${s}x${s}@2x.png"
done
iconutil -c icns "$tmp/AppIcon.iconset" -o AppIcon.icns
rm -rf "$tmp"
echo "wrote $(pwd)/AppIcon.icns"
