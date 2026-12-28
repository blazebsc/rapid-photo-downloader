#!/usr/bin/env bash
# Builds a macOS .app bundle and drag-and-drop DMG for the C++/Qt6 port.
# Run on macOS with Qt6 (and Homebrew exiv2/libmediainfo/libheif/libraw) installed.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
DIST_DIR="${DIST_DIR:-$ROOT/dist}"
APP_NAME="Rapid Photo Downloader"
APP="$BUILD_DIR/rapid-photo-downloader.app"
STAGE="$DIST_DIR/dmg"

cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD_DIR"
ctest --test-dir "$BUILD_DIR" --output-on-failure

# Find macdeployqt (Qt6 from Homebrew or Qt online installer).
MACDEPLOYQT="${MACDEPLOYQT:-$(command -v macdeployqt || true)}"
if [ -z "$MACDEPLOYQT" ] && command -v brew >/dev/null 2>&1; then
    MACDEPLOYQT="$(brew --prefix qt 2>/dev/null)/bin/macdeployqt"
fi
if [ ! -x "$MACDEPLOYQT" ]; then
    echo "macdeployqt not found; set MACDEPLOYQT=/path/to/macdeployqt" >&2
    exit 1
fi

"$MACDEPLOYQT" "$APP" -always-overwrite

# Translations (converted .po -> .qm by CMake when lrelease is available).
if [ -d "$BUILD_DIR/translations" ]; then
    mkdir -p "$APP/Contents/MacOS/translations"
    cp "$BUILD_DIR/translations"/*.qm "$APP/Contents/MacOS/translations/" 2>/dev/null || true
fi

# Application icon.
ICON_SRC="$ROOT/python/data/icons/512x512/apps/rapid-photo-downloader.png"
if [ -f "$ICON_SRC" ]; then
    ICONSET="$BUILD_DIR/rpd.iconset"
    rm -rf "$ICONSET"
    mkdir -p "$ICONSET"
    for size in 16 32 128 256 512; do
        sips -z "$size" "$size" "$ICON_SRC" --out "$ICONSET/icon_${size}x${size}.png" >/dev/null
        double=$((size * 2))
        sips -z "$double" "$double" "$ICON_SRC" --out "$ICONSET/icon_${size}x${size}@2x.png" >/dev/null
    done
    iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/rapid-photo-downloader.icns" || true
    rm -rf "$ICONSET"
fi

# Sign with a Developer ID when configured; otherwise ad-hoc sign for local use.
SIGN_IDENTITY="${MACOS_SIGN_IDENTITY:-}"
if [ -n "$SIGN_IDENTITY" ]; then
    codesign --force --deep --options runtime --timestamp --sign "$SIGN_IDENTITY" "$APP"
else
    codesign --force --deep --sign - "$APP" >/dev/null 2>&1 || true
fi

rm -rf "$STAGE"
mkdir -p "$STAGE" "$DIST_DIR"
cp -R "$APP" "$STAGE/$APP_NAME.app"
ln -s /Applications "$STAGE/Applications"

DMG="$DIST_DIR/RapidPhotoDownloader-${VERSION:-0.9.38a1.dev1}-macOS.dmg"
rm -f "$DMG"
hdiutil create -volname "$APP_NAME" -srcfolder "$STAGE" -ov -format UDZO "$DMG" >/dev/null
if [ -n "$SIGN_IDENTITY" ] && [ -n "${MACOS_NOTARY_PROFILE:-}" ]; then
    xcrun notarytool submit "$DMG" --keychain-profile "$MACOS_NOTARY_PROFILE" --wait
    xcrun stapler staple "$DMG"
fi
echo "Built $DMG"
