#!/bin/bash
# Package a .dmg: double-click to mount, drag the app into Applications
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
VER=$(sed -n 's/^project(QuadWarp VERSION \([0-9.]*\) .*/\1/p' "$ROOT/CMakeLists.txt")
APP_NAME="QuadWarp"
APP="$ROOT/QuadWarp.app"
OUT_DIR="$ROOT/dist"
DMG="$OUT_DIR/QuadWarp-$VER-macOS.dmg"

bash "$HERE/build.sh"

echo "== assembling the disk image =="
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
cp -R "$APP" "$STAGE/$APP_NAME.app"
ln -s /Applications "$STAGE/Applications"

# Optional: fixed window size and icon position (only works in a GUI session; failure is harmless)
osascript >/dev/null 2>&1 <<'APPLESCRIPT' || true
tell application "Finder" to set desktop position of desktop to {0, 0}
APPLESCRIPT

mkdir -p "$OUT_DIR"
rm -f "$DMG"
hdiutil create \
    -volname "$APP_NAME $VER" \
    -srcfolder "$STAGE" \
    -fs HFS+ \
    -format UDZO \
    -imagekey zlib-level=9 \
    -ov \
    "$DMG" > /dev/null

echo "done: $DMG"
du -h "$DMG"
