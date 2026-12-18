#!/bin/bash
# 打包成 .dmg：双击挂载 → 把 App 拖进 Applications
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/.." && pwd)
VER="1.0.0"
APP_NAME="QuadWarp"
APP="$ROOT/QuadWarp.app"
OUT_DIR="$ROOT/dist"
DMG="$OUT_DIR/QuadWarp-$VER-macOS.dmg"

bash "$HERE/build.sh"

echo "== 组装磁盘映像 =="
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
cp -R "$APP" "$STAGE/$APP_NAME.app"
ln -s /Applications "$STAGE/Applications"

# 可选：给窗口一个固定大小和图标位置（只在有 GUI 会话时生效，失败不影响打包）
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

echo "完成：$DMG"
du -h "$DMG"
