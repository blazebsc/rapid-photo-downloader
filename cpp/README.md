# Rapid Photo Downloader — C++ / Qt6 port

Cross-platform C++20 / Qt6 rewrite alongside the Python codebase. Nothing in `raphodo/` depends on this directory.

## Build, test, run

Requires Qt 6.5+ and a C++20 compiler. On Linux, libgphoto2 is linked automatically when found via pkg-config.

```sh
cmake -S cpp -B cpp/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build cpp/build
ctest --test-dir cpp/build --output-on-failure

./cpp/build/rapid-photo-downloader                          # Qt6 Widgets desktop app
./cpp/build/rpd-cli --list                                  # discovered volumes + cameras
./cpp/build/rpd-cli --scan /path/to/card --all              # scan folder (or gphoto2:// URI)
./cpp/build/rpd-cli --download /path/to/card --dest ~/Pictures/rpd --verify-md5
```

## What works vs what is platform-verified

| Area | Source | Linux | macOS | Windows |
|---|---|---|---|---|
| Mounted volume / card / folder | `src/source/filesystemsource.cpp` | **Built + tested** | Syntax-checked | Syntax-checked |
| PTP camera via libgphoto2 | `src/source/gphotosource.cpp` | **Built + tested** (live hardware open + error path) | off | off |
| MTP / iOS via WPD (COM) | `src/source/wpdsource.cpp` | n/a | n/a | **Syntax-checked** (mingw-w64 against WPD headers); not run on hardware |
| Camera / iPhone via ImageCaptureCore | `src/source/icdevicesource.mm` | n/a | **Syntax-checked** (clang ARC against macOS SDK); not run on hardware | n/a |
| Naming engine (`generatename.py` port) | `src/core/namegenerator.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| Download/rename pipeline (`renameandmovefile.py` port) | `src/core/downloader.*` | **Built + tested** (end-to-end) | Syntax-checked | Syntax-checked |
| Metadata (`metadataphoto.py`, `metadataexiftool.py`, `metadatavideo.py`) | `src/core/metadata.*`, `src/core/exiftoolprocess.*` | **Built + tested** (Exiv2 + MediaInfo + ExifTool batch) | Syntax-checked | Syntax-checked |
| Preferences & downloads-today (`preferences.py`) | `src/core/preferences.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| Download history (`rpdsql.py` `DownloadedSQL`) | `src/core/history.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| RAW+JPEG sync (`SyncRawJpeg`) | `src/core/syncrawjpeg.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| Backup pipeline (`backupfile.py`) | `src/core/backup.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| Thumbnails & caches (`cache.py`, `thumbnailextractor.py`, `heif.py`) | `src/core/cache.*`, `src/core/thumbnailer.*` | **Built + tested** (Exiv2 previews, LibRaw, libheif, Qt6 Multimedia video frames, SQLite+FDO caches) | Syntax-checked | Syntax-checked |
| Scan enrichment (`scan.py` metadata/history) | `src/core/scanner.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| App orchestration (`rapid.py` / `copyfiles.py` core flow) | `src/core/controller.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| Timeline grouping (`proximity.py`) & folder previews (`folderspreview.py`) | `src/core/proximity.*`, `src/core/folderspreview.*` | **Built + tested** | Syntax-checked | Syntax-checked |
| Desktop GUI (`rapid.py` window + `ui/*.py`) | `src/ui/*` (`rapid-photo-downloader`) | **Built + run under Xvfb** (scan, thumbnails, download, backup, history verified end-to-end; see screenshots test) | Syntax-checked | Syntax-checked |
| CLI options (`argumentsparse.py`) | `src/ui/main.cpp` + `rpd-cli` | **Built + tested** (`--version`, `--detailed-version`, `--extensions`, `--reset`, `--forget-remembered-files`, `--delete-thumbnail-cache`, `--camera-info`, destination/backup/renaming overrides, positional path) | Syntax-checked | Syntax-checked |
| Logging, single-instance lock, gettext→.qm translations | `src/ui/main.cpp`, `CMakeLists.txt` | **Built** (`.po` files compile to `.qm` via `lrelease`) | Same pipeline | Same pipeline |

Verified on Linux with GCC and Clang, plus ASan/UBSan on all tests. Windows/macOS code paths were syntax-checked with a cross-compiler targeting the platform headers; runtime hardware testing on those OSes is still required.

## Naming and download pipeline (ports)

### `NameGenerator` (`src/core/namegenerator.h/.cpp`) — port of `generatename.py`

- Preference tokens mirror `generatenameconfig.py`: `NamePrefs::DateTime`, `Metadata`, `Filename`, `Sequences`, `Text`, `JobCode`, separator, date formats (`YYYYMMDD`, `YYYY-MM-DD`, `Month (full)`, ...), metadata tokens (aperture, ISO, exposure time alternative format, focal length, camera make/model, short/hyphenated short camera model, serial, shutter count padding, file number folder/all, owner, artist, copyright; video codec/width/height/fps/length), sequence tokens and padding, case options, extension case.
- Defaults match `preferences.py`: photo/video subfolder `YYYY/YYYYMMDD`, rename original base name, extension lowercase.
- Ports `filter_strip_characters`, subfolder character cleanup, `truncate_before_unwanted_subfolder_component`, `letters()`, exposure-time alternative formatting, and `generate_short_camera_model()` (tested against the Python implementation, including its real output where the old doctest differs).
- Missing metadata is reported through `GenerationProblem` and falls back to modification time where the Python code does.

### `Downloader` (`src/core/downloader.h/.cpp`) — port of `renameandmovefile.py`

- Sorts by modification time, downloads main file + sidecars (`THM`, audio, `.XMP`, `.LOG`) to a temporary folder under the destination using `DeviceSource::download()`, then generates subfolder/filename and moves them into place.
- Conflict resolution: `Skip` (fails with "File already exists") or `AddIdentifier` (`_1`, `_2`, ... appended to base name, result marked warning).
- Moves sidecars with matching base name and extension-case preference.
- Advances session/letter/stored/downloads-today sequence state only on successful move; wraps stored number at Qt's max int.
- Optional `MetadataProvider` callback supplies `FileMetadata` for the downloaded temp file (default empty -> mtime fallback). This is the seam where Exiv2/ExifTool metadata extraction plugs in.
- Failed/cancelled downloads leave no partial destination files (`QSaveFile` + temp dir cleanup) and never advance sequence numbers.

Ported alongside: metadata extraction (`MetadataReader`), `DownloadedSQL` history, `Preferences`/QSettings and `DownloadsTodayTracker`, `SyncRawJpeg`, `BackupManager`, `Thumbnailer` + `ThumbnailCacheSql` + FDO caches, `Scanner` and `AppCore` orchestration.

**Desktop GUI** (`src/ui/`): faithful recreation of the original Python app's layout, palette and widgets using the original Fusion light/dark palettes (`ui/theme.*`) and the project's own SVG icons and thumbnail artwork (`assets/`, embedded via `resources.qrc`): top bar with source selector, blue pill Download button and menu button; rotated Timeline and Destination/Rename/Job Code/Back Up tabs; QPanelView headers; Devices/This Computer toggle switches; painted storage-use bars and stats; dark timeline cells with slider; destination folder trees with provisional-subfolder previews; original pale-gray thumbnail cards with checkboxes and extension badges; backup panel with projected storage row and options; and the Show/Sort/Select All control row with status bar progress. Newly detected cameras/devices are checked and scanned automatically, showing a header spinner, "Probing..." row, "Scanning …" status message and the indeterminate status-bar progress bar like the original; thumbnail generation reports determinate progress and completion returns to the marked-file summary. Existing media in the configured photo/video destination folders is imported into the download history so previously downloaded camera files are recognised, and camera/phone preview thumbnails are fetched and cached for the grid along with local Exiv2/LibRaw/libheif/Qt6 Multimedia thumbnails. Theme can be set to system/light/dark in Preferences → Display → Theme or with `--theme dark|light|system`; dark mode uses the original KDE-style dark Fusion palette. Also includes device polling/source panel, "This Computer" folder source, background Exiv2/LibRaw/libheif/Qt6 Multimedia thumbnail generation, timeline grouped by time proximity (adjustable slider), planned-subfolder preview (creates/cleans provisional folders), destination/job-code/rename/backup panels, preferences dialog (all main preference tabs plus language selector, cache delete/optimize and history maintenance), token-based name editor with custom preset saving, error log and about/tip dialogs, menu (preferences, error log, clear completed downloads, help, tip of the day, problem report, donation, translate, about, quit), progress/cancel with ETA, automatic download at startup/insertion and auto-exit options, single-instance lock, rotating file logging in `<cache>/rapid-photo-downloader/log/`, SIGINT/SIGTERM cleanup for provisional folders, translated UI loading converted `.qm` files, app icon lookup, and desktop/icon/translation CMake install rules.

Remaining polish: update-check network feature, richer structured error-report links/notifications, and runtime hardware testing on Windows/macOS (syntax-checked there; Linux GUI tested under Xvfb; Linux AppImage/.deb/tarball built and AppImage verified running).

## `DeviceSource` contract

- **Synchronous, plain C++ (not QObject).** Call from `QThreadPool` worker threads. A single `DeviceSource` instance is used by one thread at a time (USB/PTP sessions are stateful). macOS marshals ImageCaptureCore calls onto the main thread internally and pumps the main run loop while waiting.
- **`scan()` is implemented once on the base class** — backends only supply `listFiles()` returning raw `RemoteFile` entries and `readChunk()` for byte ranges. Shared logic applies `ScanOptions`, drops zero-byte files, classifies `FileKind`/`ExtensionType`, and attaches `.xmp`, `.wav`/`.mp3`, `.log`, and video-only `.thm` sidecars by folder + base name.
- **`download()` streams chunks into an atomic `QSaveFile`** with exact byte-count verification, streaming MD5, `mtime` preservation, and cleanup on cancel/error. Virtual for backends needing direct file downloads.
- **`supportsPartialRead()`** replaces Python's `entire_photo_required` / `entire_video_required`: all three backends support ranged reads (libgphoto2 `gp_camera_file_read`, WPD `IStream`, ImageCaptureCore `requestReadDataAtOffset:length:`).
- **URIs:** `file://...`, `gphoto2://<portEnc>/<modelEnc>`, `wpd://<pnpIdEnc>`, `icdevice://<uuidEnc>`.

## Packaging

Linux artifacts (already built in `cpp/dist/`):

```sh
# Self-contained AppImage (requires a release build + linuxdeploy with appimage output plugin)
PATH=/path/to/linuxdeploy/bin:$PATH ./cpp/packaging/linux/build_appimage.sh
# -> cpp/dist/Rapid_Photo_Downloader-x86_64.AppImage

# Debian/Ubuntu .deb (uses ar/tar, no dpkg-dev required)
./cpp/packaging/linux/build_deb.sh
# -> cpp/dist/rapid-photo-downloader-cpp_0.9.38~a1.dev1_amd64.deb

# CPack tarball
cd cpp/build && cpack -G TGZ
```

> Note: the distro-packaged `linuxdeploy` in some rolling distros bundles an old `strip`
> that cannot handle `.relr.dyn` sections; download the continuous linuxdeploy AppImage
> into a directory and prepend it to `PATH` (as the GitHub workflow does).

Windows/macOS packaging scripts live in `cpp/packaging/` and are wired into
`.github/workflows/cpp-build.yml`:

- `packaging/windows/bundle_msys2.sh` stages the executable, Qt/MSYS DLLs, plugins and
  translations and creates a portable ZIP; `packaging/windows/rpd.iss` builds the Inno
  Setup installer (`ISCC.exe /DStagedDir=... rpd.iss`).
- `packaging/macos/build_dmg.sh` runs `macdeployqt`, generates the `.icns`, ad-hoc signs
  the app and creates the drag-and-drop DMG.

## Platform backend details

- **Linux `GPhotoSource`:** libgphoto2 C API port of `camera.py` folder discovery (`foldersToScan`, `PRIVATE`/`MP_ROOT`, nested `SLOT 1` fallback), file listing/info, chunked reads. If a phone/camera is mounted by GVFS/KIO, `gp_camera_init` returns `GP_ERROR_IO_USB_CLAIM`; the device controller still needs the GIO unmount hook (or user prompt) before opening, as Python does in `devices.py`.
- **Windows `WpdSource`:** COM `IPortableDeviceManager::GetDevices` discovery (two-call pattern), `IPortableDevice::Open` with client info, recursive `EnumObjects`, batched property reads, folder skipping, `IStream` range reads. Uses `INITGUID` in this TU instead of linking `PortableDeviceGuids.lib`. Needs a real Windows build + device test.
- **macOS `IcDeviceSource`:** `ICDeviceBrowser` discovery filtered to cameras (covers iPhones too, no macFUSE), block API session open/close, content catalog walk (`contents` with `mediaFiles` fallback, plus native `sidecarFiles`), byte-range reads via `requestReadDataAtOffset:length:completion:`. Must run on a process with a Cocoa run loop (normal Qt GUI app qualifies; a bare CLI will stall when pumping the main run loop).

## Layout

```
cpp/
├── CMakeLists.txt
├── src/
│   ├── ui/
│   │   ├── mainwindow.h/.cpp        # main window, worker threads, orchestration
│   │   ├── panels.h/.cpp            # source/destination/rename/backup/job code panels
│   │   ├── timelinepanel.h/.cpp     # proximity timeline
│   │   ├── preferencesdialog.h/.cpp # preferences dialog
│   │   ├── nameeditor.h/.cpp        # token-based naming rule editor
│   │   └── main.cpp                 # GUI entry point + CLI argument handling
│   ├── core/
│   │   ├── result.h
│   │   ├── filetypes.h/.cpp
│   │   ├── devicesource.h/.cpp
│   │   ├── devicefactory.h/.cpp
│   │   ├── namegenerator.h/.cpp     # generatename.py + generatenameconfig.py port
│   │   ├── downloader.h/.cpp        # renameandmovefile.py pipeline port
│   │   ├── exiftoolprocess.h/.cpp   # batch-mode ExifTool via QProcess
│   │   ├── metadata.h/.cpp          # Exiv2 + MediaInfo + ExifTool metadata
│   │   ├── history.h/.cpp           # DownloadedSQL (QtSql)
│   │   ├── preferences.h/.cpp       # QSettings Preferences + DownloadsTodayTracker
│   │   ├── syncrawjpeg.h/.cpp       # SyncRawJpeg
│   │   ├── backup.h/.cpp            # backupfile.py port
│   │   ├── cache.h/.cpp             # ThumbnailCacheSql + FDO caches
│   │   ├── thumbnailer.h/.cpp       # thumbnail extraction (Exiv2/LibRaw/libheif/Qt6 Multimedia)
│   │   ├── scanner.h/.cpp           # scan.py enrichment (metadata + history)
│   │   └── controller.h/.cpp        # AppCore headless orchestration
│   ├── source/
│   │   ├── filesystemsource.*
│   │   ├── gphotosource.*
│   │   ├── wpdsource.*
│   │   └── icdevicesource.*         # pure C++ header + Objective-C++ .mm
│   └── cli/main.cpp
└── tests/
    ├── test_core.cpp                # filetypes, scan/sidecars, download guards
    └── test_download.cpp            # naming tokens + end-to-end downloader tests
```

## Next milestones

1. **Metadata extraction seam:** Exiv2/ExifTool reader implementing `Downloader::MetadataProvider` (EXIF/XMP/IPTC fields feeding `FileMetadata`), plus `QProcess`-based ExifTool batch service for formats Exiv2 cannot handle.
2. **History + sync RAW/JPEG:** `DownloadedSQL` equivalent (Qt6::Sql or sqlite3) and `SyncRawJpeg` matching with 30-second EXIF tolerance.
3. **Thumbnails & previews:** LibRaw embedded previews, libheif, Qt6 Multimedia video frames, ExifTool fallback, thumbnail cache.
4. **Qt6 Widgets UI:** port `raphodo/ui/*.py`, reuse translations via `lconvert`.
5. **Packaging:** `windeployqt` + Inno Setup/WiX; `macdeployqt` + codesign/notarization.
