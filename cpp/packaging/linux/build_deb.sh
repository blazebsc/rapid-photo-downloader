#!/usr/bin/env bash
# Builds a Debian/Ubuntu .deb package without requiring dpkg-dev (uses ar + tar).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/cpp/build}"
DIST_DIR="${DIST_DIR:-$ROOT/cpp/dist}"
VERSION="0.9.38a1.dev1"
DEB_VERSION="0.9.38~a1.dev1"
PKG_DIR="$DIST_DIR/deb/rapid-photo-downloader_${DEB_VERSION}_amd64"

if [ ! -x "$BUILD_DIR/rapid-photo-downloader" ]; then
    cmake -S "$ROOT/cpp" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$BUILD_DIR"
fi

rm -rf "$DIST_DIR/deb"
mkdir -p "$PKG_DIR/DEBIAN" "$DIST_DIR"
DESTDIR="$PKG_DIR" cmake --install "$BUILD_DIR" --prefix /usr >/dev/null

cat > "$PKG_DIR/DEBIAN/control" <<EOF
Package: rapid-photo-downloader-cpp
Version: ${DEB_VERSION}
Section: graphics
Priority: optional
Architecture: amd64
Maintainer: Damon Lynch <damonlynch@gmail.com>
Depends: libqt6core6, libqt6gui6, libqt6widgets6, libqt6sql6, libqt6multimedia6, libqt6network6, libqt6svg6, libexiv2-27 | libexiv2-28, libmediainfo0v5, libheif1, libraw23 | libraw20, libgphoto2-6, libimage-exiftool-perl
Description: Downloads, renames and backs up photos and videos
 Rapid Photo Downloader downloads, renames and backs up photos and videos from
 cameras, phones, memory cards and other devices. This is the C++/Qt6 port.
EOF

(cd "$PKG_DIR" && find usr -type f -print0 | xargs -0 md5sum > DEBIAN/md5sums)
tar -czf "$DIST_DIR/deb/control.tar.gz" -C "$PKG_DIR/DEBIAN" .
tar -czf "$DIST_DIR/deb/data.tar.gz" -C "$PKG_DIR" usr
printf '2.0\n' > "$DIST_DIR/deb/debian-binary"
OUT="$DIST_DIR/rapid-photo-downloader-cpp_${DEB_VERSION}_amd64.deb"
rm -f "$OUT"
(cd "$DIST_DIR/deb" && ar r "$OUT" debian-binary control.tar.gz data.tar.gz)
echo "Built $OUT"
