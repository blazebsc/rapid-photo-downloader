#!/usr/bin/env bash
# Builds a self-contained Linux AppImage for Rapid Photo Downloader (C++/Qt6 port).
# Requires: cmake, ninja (or make), a release build, linuxdeploy with the appimage plugin,
# and Qt6's runtime plugins on the build machine (qmake6 from qt6-base).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/cpp/build}"
DIST_DIR="${DIST_DIR:-$ROOT/cpp/dist}"
APPDIR="$DIST_DIR/AppDir"

if [ ! -x "$BUILD_DIR/rapid-photo-downloader" ]; then
    cmake -S "$ROOT/cpp" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$BUILD_DIR"
fi

QMAKE_BIN="${QMAKE_BIN:-qmake6}"
QT_PLUGINS_SRC="${QT_PLUGIN_DIR:-$("$QMAKE_BIN" -query QT_INSTALL_PLUGINS)}"
DESKTOP_FILE="$BUILD_DIR/net.damonlynch.RapidPhotoDownloader.desktop"
if [ ! -f "$DESKTOP_FILE" ]; then
    # Generate the cleaned desktop file if it was not built yet.
    cmake -S "$ROOT/cpp" -B "$BUILD_DIR" >/dev/null
    cmake --build "$BUILD_DIR" --target rpd_desktop_file >/dev/null
fi

rm -rf "$APPDIR"
mkdir -p "$APPDIR"
DESTDIR="$APPDIR" cmake --install "$BUILD_DIR" --prefix /usr >/dev/null

# Deploy Qt runtime plugins into usr/plugins and point Qt at them via qt.conf.
mkdir -p "$APPDIR/usr/plugins"/{platforms,sqldrivers,imageformats,iconengines,multimedia,xcbglintegrations}
for f in libqxcb.so libqwayland.so libqoffscreen.so libqminimal.so; do
    [ -f "$QT_PLUGINS_SRC/platforms/$f" ] && cp "$QT_PLUGINS_SRC/platforms/$f" "$APPDIR/usr/plugins/platforms/"
done
[ -f "$QT_PLUGINS_SRC/sqldrivers/libqsqlite.so" ] && \
    cp "$QT_PLUGINS_SRC/sqldrivers/libqsqlite.so" "$APPDIR/usr/plugins/sqldrivers/"
for f in libqjpeg.so libqtiff.so libqgif.so libqico.so libqwbmp.so libqwebp.so libqsvg.so; do
    [ -f "$QT_PLUGINS_SRC/imageformats/$f" ] && cp "$QT_PLUGINS_SRC/imageformats/$f" "$APPDIR/usr/plugins/imageformats/"
done
[ -f "$QT_PLUGINS_SRC/iconengines/libqsvgicon.so" ] && \
    cp "$QT_PLUGINS_SRC/iconengines/libqsvgicon.so" "$APPDIR/usr/plugins/iconengines/"
if [ -d "$QT_PLUGINS_SRC/multimedia" ]; then
    cp -r "$QT_PLUGINS_SRC/multimedia/." "$APPDIR/usr/plugins/multimedia/"
fi
for dir in wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration; do
    if [ -d "$QT_PLUGINS_SRC/$dir" ]; then
        mkdir -p "$APPDIR/usr/plugins/$dir"
        cp -r "$QT_PLUGINS_SRC/$dir/." "$APPDIR/usr/plugins/$dir/"
    fi
done
for f in libqxcb-glx-integration.so libqxcb-egl-integration.so; do
    [ -f "$QT_PLUGINS_SRC/xcbglintegrations/$f" ] && cp "$QT_PLUGINS_SRC/xcbglintegrations/$f" "$APPDIR/usr/plugins/xcbglintegrations/"
done

cat > "$APPDIR/usr/bin/qt.conf" <<'EOF'
[Paths]
Prefix=..
Plugins=plugins
EOF

ICON_FILE="$ROOT/data/icons/256x256/apps/rapid-photo-downloader.png"
mkdir -p "$DIST_DIR"
cd "$DIST_DIR"

LINUXDEPLOY="${LINUXDEPLOY_BIN:-linuxdeploy}"
"$LINUXDEPLOY" --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/rapid-photo-downloader" \
    --desktop-file "$DESKTOP_FILE" \
    --icon-file "$ICON_FILE" \
    --deploy-deps-only "$APPDIR/usr/plugins" \
    --output appimage

OUTPUT=$(find "$DIST_DIR" -maxdepth 1 -type f -name "*.AppImage" | head -1)
FINAL="$DIST_DIR/Rapid_Photo_Downloader-x86_64.AppImage"
if [ -z "$OUTPUT" ]; then
    echo "AppImage build did not produce an output file" >&2
    exit 1
fi
if [ "$OUTPUT" != "$FINAL" ]; then
    mv -f "$OUTPUT" "$FINAL"
fi
chmod +x "$FINAL"
echo "Built $FINAL"
