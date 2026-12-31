#!/bin/bash
# QuadWarp -- one-shot build into a .app bundle
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
APP="$ROOT/QuadWarp.app"
NAME="QuadWarp"
VER=$(sed -n 's/^project(QuadWarp VERSION \([0-9.]*\) .*/\1/p' "$ROOT/CMakeLists.txt")

echo "== compiling (universal arm64 + x86_64) =="
mkdir -p "$ROOT/.obj"
clang++ -std=c++17 -O2 -fobjc-arc -mmacosx-version-min=11.0 \
    -arch arm64 -arch x86_64 \
    -I "$ROOT/include" \
    -o "$ROOT/.obj/$NAME" \
    "$ROOT/src/qw_core.cpp" "$ROOT/src/qw_enhance.cpp" "$ROOT/src/qw_refine.cpp" "$ROOT/src/qw_pdf.cpp" \
    "$ROOT/src/qw_io.mm" "$ROOT/src/qw_i18n.cpp" "$ROOT/src/qw_theme.cpp" "$ROOT/src/qw_prefs.cpp" \
    "$ROOT/src/qw_progress.cpp" "$ROOT/src/qw_job.cpp" "$ROOT/src/qw_tiff.cpp" \
    "$ROOT/src/qw_formats.cpp" "$ROOT/src/qw_cli.cpp" \
    -DQW_VERSION=\"$VER\" \
    "$ROOT/src/qw_ui.mm" \
    -framework Cocoa -framework ImageIO -framework CoreGraphics \
    -framework UniformTypeIdentifiers

echo "== assembling the bundle =="
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$ROOT/.obj/$NAME" "$APP/Contents/MacOS/$NAME"

# icon
if [ -f "$ROOT/resources/AppIcon.icns" ]; then
    cp "$ROOT/resources/AppIcon.icns" "$APP/Contents/Resources/AppIcon.icns"
fi

cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>$NAME</string>
  <key>CFBundleDisplayName</key><string>QuadWarp</string>
  <key>CFBundleExecutable</key><string>$NAME</string>
  <key>CFBundleIdentifier</key><string>com.ruiling.quadwarp.native</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$VER</string>
  <key>CFBundleVersion</key><string>$VER</string>
  <key>LSMinimumSystemVersion</key><string>11.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSPrincipalClass</key><string>NSApplication</string>
  <key>CFBundleDocumentTypes</key>
  <array>
    <dict>
      <key>CFBundleTypeName</key><string>Image</string>
      <key>CFBundleTypeRole</key><string>Viewer</string>
      <key>LSHandlerRank</key><string>Alternate</string>
      <key>LSItemContentTypes</key><array><string>public.image</string></array>
    </dict>
  </array>
</dict>
</plist>
PLIST

echo "== signing =="
codesign --force --deep --sign - "$APP" 2>/dev/null || true
xattr -cr "$APP" 2>/dev/null || true

echo "done: $APP"
du -sh "$APP"
du -h "$APP/Contents/MacOS/$NAME"
