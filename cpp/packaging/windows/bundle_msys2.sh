#!/usr/bin/env bash
# Stages a portable Windows build from an MSYS2 MINGW64 build tree, copying Qt/MSYS
# runtime DLLs and plugins next to rapid-photo-downloader.exe.
# Run inside an MSYS2 MINGW64 shell after building cpp/build.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/cpp/build}"
DIST_DIR="${DIST_DIR:-$ROOT/cpp/dist/win}"
STAGE="$DIST_DIR/Rapid Photo Downloader"

rm -rf "$STAGE"
mkdir -p "$STAGE"/{platforms,sqldrivers,imageformats,multimedia,iconengines,translations,licenses}
cp "$BUILD_DIR/rapid-photo-downloader.exe" "$STAGE/"
cp "$BUILD_DIR/rpd-cli.exe" "$STAGE/" 2>/dev/null || true
cp "$ROOT/LICENSE" "$STAGE/licenses/"

MINGW_BIN="${MINGW_PREFIX:-/mingw64}/bin"
QT_PLUGINS="$MINGW_BIN/../share/qt6/plugins"
for f in platforms/qwindows.dll sqldrivers/qsqlite.dll \
         imageformats/qjpeg.dll imageformats/qtiff.dll imageformats/qgif.dll \
         imageformats/qico.dll imageformats/qwebp.dll \
         multimedia/ffmpegmediaplugin.dll; do
    src="$QT_PLUGINS/$f"
    if [ -f "$src" ]; then
        mkdir -p "$STAGE/$(dirname "$f")"
        cp "$src" "$STAGE/$f"
    fi
done

# Copy every non-system DLL dependency reported by ldd for the executable and plugins.
collect_dlls() {
    local target="$1"
    ldd "$target" 2>/dev/null | awk '{print $3}' | while read -r dll; do
        [ -f "$dll" ] || continue
        case "$(basename "$dll")" in
            KERNEL32.dll|USER32.dll|GDI32.dll|ADVAPI32.dll|SHELL32.dll|ole32.dll|\
            COMCTL32.dll|WS2_32.dll|msvcrt.dll|RPCRT4.dll|SETUPAPI.dll|dbghelp.dll|\
            WINMM.dll|IPHLPAPI.dll|BCRYPT.dll|CRYPT32.dll|OLEAUT32.dll|SHLWAPI.dll|\
            UxTheme.dll|DWMAPI.dll|COMDLG32.dll|IMM32.dll|VERSION.dll|NTDLL.dll|\
            api-ms-win-*|ext-ms-win-*) continue ;;
        esac
        cp -n "$dll" "$STAGE/" 2>/dev/null || true
    done
}

collect_dlls "$STAGE/rapid-photo-downloader.exe"
find "$STAGE" -maxdepth 2 \( -name "*.dll" -o -name "*.exe" \) -path "*/platforms/*" -o \
    -path "*/sqldrivers/*" -o -path "*/imageformats/*" -o -path "*/multimedia/*" | \
    while read -r plugin; do collect_dlls "$plugin"; done

for f in "$MINGW_BIN"/Qt6*.dll "$MINGW_BIN"/libstdc++-6.dll "$MINGW_BIN"/libgcc_s_seh-1.dll \
         "$MINGW_BIN"/libwinpthread-1.dll; do
    [ -f "$f" ] && cp -n "$f" "$STAGE/" 2>/dev/null || true
done

if [ -d "$BUILD_DIR/translations" ]; then
    cp "$BUILD_DIR/translations"/*.qm "$STAGE/translations/" 2>/dev/null || true
fi

mkdir -p "$DIST_DIR"
ARCHIVE="$DIST_DIR/RapidPhotoDownloader-Windows-x86_64.zip"
rm -f "$ARCHIVE"
(cd "$DIST_DIR" && cmake -E tar cf "$ARCHIVE" --format=zip "Rapid Photo Downloader")
echo "Staged $STAGE"
echo "Built $ARCHIVE"
if command -v iscc >/dev/null 2>&1 || [ -x "/c/Program Files (x86)/Inno Setup 6/ISCC.exe" ]; then
    ISCC="${ISCC:-/c/Program Files (x86)/Inno Setup 6/ISCC.exe}"
    "$ISCC" "/DStagedDir=$(cygpath -w "$STAGE")" "$SCRIPT_DIR/rpd.iss" || true
fi
