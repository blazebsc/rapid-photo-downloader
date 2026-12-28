cmake_minimum_required(VERSION 3.24)

project(RapidPhotoDownloader VERSION 0.9.38 LANGUAGES CXX)
set(RPD_VERSION "0.9.38a1.dev1")

if(APPLE)
    enable_language(OBJCXX)
endif()
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Sql Gui Widgets Multimedia Concurrent Svg Network)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

add_library(rpdcore STATIC
    src/core/filetypes.cpp
    src/core/devicesource.cpp
    src/core/devicefactory.cpp
    src/core/namegenerator.cpp
    src/core/namepresets.cpp
    src/core/downloader.cpp
    src/core/exiftoolprocess.cpp
    src/core/metadata.cpp
    src/core/history.cpp
    src/core/preferences.cpp
    src/core/syncrawjpeg.cpp
    src/core/backup.cpp
    src/core/cache.cpp
    src/core/thumbnailer.cpp
    src/core/scanner.cpp
    src/core/controller.cpp
    src/core/proximity.cpp
    src/core/folderspreview.cpp
    src/core/deviceactions.cpp
    src/core/wslutils.cpp
    src/core/iosutils.cpp
    src/core/automount.cpp
    src/source/filesystemsource.cpp
)

target_include_directories(rpdcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(rpdcore PUBLIC Qt6::Core Qt6::Sql Qt6::Gui Qt6::Multimedia Qt6::Network)

if(MSVC)
    target_compile_options(rpdcore PRIVATE /W4 /utf-8)
else()
    target_compile_options(rpdcore PRIVATE -Wall -Wextra)
endif()

find_package(PkgConfig QUIET)
# Some distro .pc files reference include paths from build-time dependencies that
# are not installed (e.g. Ubuntu's libmediainfo lists /usr/include/sysprof-6).
# Strip non-existent include directories from imported pkg-config targets.
function(rpd_strip_missing_pkg_includes target_name)
    if(NOT TARGET "${target_name}")
        return()
    endif()
    get_target_property(_incs "${target_name}" INTERFACE_INCLUDE_DIRECTORIES)
    if(NOT _incs)
        return()
    endif()
    set(_kept)
    foreach(_dir IN LISTS _incs)
        if(EXISTS "${_dir}")
            list(APPEND _kept "${_dir}")
        endif()
    endforeach()
    set_target_properties("${target_name}" PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_kept}")
endfunction()
if(PkgConfig_FOUND)
    pkg_check_modules(EXIV2 QUIET IMPORTED_TARGET exiv2)
    if(EXIV2_FOUND)
        target_link_libraries(rpdcore PRIVATE PkgConfig::EXIV2)
        target_compile_definitions(rpdcore PUBLIC RPD_HAS_EXIV2=1
            RPD_EXIV2_VERSION="${EXIV2_VERSION}")
    else()
        message(STATUS "exiv2 not found: photo metadata falls back to ExifTool")
    endif()

    pkg_check_modules(MEDIAINFO QUIET IMPORTED_TARGET libmediainfo)
    if(MEDIAINFO_FOUND)
        target_link_libraries(rpdcore PRIVATE PkgConfig::MEDIAINFO)
        target_compile_definitions(rpdcore PUBLIC RPD_HAS_MEDIAINFO=1
            RPD_MEDIAINFO_VERSION="${MEDIAINFO_VERSION}")
    else()
        message(STATUS "libmediainfo not found: video metadata falls back to ExifTool")
    endif()

    pkg_check_modules(LIBHEIF QUIET IMPORTED_TARGET libheif)
    if(LIBHEIF_FOUND)
        target_link_libraries(rpdcore PRIVATE PkgConfig::LIBHEIF)
        target_compile_definitions(rpdcore PUBLIC RPD_HAS_LIBHEIF=1
            RPD_LIBHEIF_VERSION="${LIBHEIF_VERSION}")
    endif()

    pkg_check_modules(LIBRAW QUIET IMPORTED_TARGET libraw)
    if(LIBRAW_FOUND)
        target_link_libraries(rpdcore PRIVATE PkgConfig::LIBRAW)
        target_compile_definitions(rpdcore PUBLIC RPD_HAS_LIBRAW=1
            RPD_LIBRAW_VERSION="${LIBRAW_VERSION}")
    endif()
endif()

# Linux camera PTP backend (native libgphoto2 C API).
if(UNIX AND NOT APPLE)
    if(PkgConfig_FOUND)
        pkg_check_modules(GPHOTO2 QUIET IMPORTED_TARGET libgphoto2)
    endif()
    if(GPHOTO2_FOUND)
        target_sources(rpdcore PRIVATE src/source/gphotosource.cpp)
        target_link_libraries(rpdcore PRIVATE PkgConfig::GPHOTO2)
        target_compile_definitions(rpdcore PUBLIC RPD_HAS_GPHOTO2=1
            RPD_GPHOTO2_VERSION="${GPHOTO2_VERSION}")
    else()
        message(STATUS "libgphoto2 not found: building without the Linux PTP backend")
    endif()
endif()

foreach(_rpd_pkg_target EXIV2 MEDIAINFO LIBHEIF LIBRAW GPHOTO2)
    rpd_strip_missing_pkg_includes(PkgConfig::${_rpd_pkg_target})
endforeach()

# Windows native MTP/iOS backend (COM: WPD).
if(WIN32)
    target_sources(rpdcore PRIVATE src/source/wpdsource.cpp)
    target_link_libraries(rpdcore PRIVATE ole32 uuid shlwapi)
endif()

# macOS native camera/iOS backend (Objective-C++: ImageCaptureCore).
if(APPLE)
    find_library(IMAGECAPTURECORE_FRAMEWORK ImageCaptureCore REQUIRED)
    find_library(FOUNDATION_FRAMEWORK Foundation REQUIRED)
    target_sources(rpdcore PRIVATE src/source/icdevicesource.mm)
    target_compile_options(rpdcore PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(rpdcore PRIVATE ${IMAGECAPTURECORE_FRAMEWORK} ${FOUNDATION_FRAMEWORK})
endif()

add_library(rpdgui STATIC
    src/ui/panels.cpp
    src/ui/originalwidgets.cpp
    src/ui/nameeditor.cpp
    src/ui/preferencesdialog.cpp
    src/ui/timelinepanel.cpp
    src/ui/theme.cpp
    src/ui/dialogs.cpp
    src/ui/mainwindow.cpp
)
target_include_directories(rpdgui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(rpdgui PUBLIC rpdcore Qt6::Widgets Qt6::Concurrent Qt6::Svg)

add_executable(rapid-photo-downloader src/ui/main.cpp resources.qrc)
target_link_libraries(rapid-photo-downloader PRIVATE rpdgui)
if(WIN32)
    target_sources(rapid-photo-downloader PRIVATE assets/rapid-photo-downloader.rc)
    target_include_directories(rapid-photo-downloader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    set_target_properties(rapid-photo-downloader PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
if(APPLE)
    set_target_properties(rapid-photo-downloader PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "Rapid Photo Downloader"
        MACOSX_BUNDLE_GUI_IDENTIFIER "net.damonlynch.RapidPhotoDownloader"
        MACOSX_BUNDLE_ICON_FILE "rapid-photo-downloader.icns"
        MACOSX_BUNDLE_BUNDLE_VERSION "${RPD_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${RPD_VERSION}"
        MACOSX_BUNDLE_COPYRIGHT "Copyright 2007-2026 Damon Lynch")
endif()

# Convert the existing gettext .po translations to Qt .qm files when lrelease is available.
find_program(LRELEASE_EXECUTABLE NAMES lrelease lrelease-qt6)
file(GLOB RPD_PO_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/python/po/*.po")
if(LRELEASE_EXECUTABLE AND RPD_PO_FILES)
    set(RPD_TRANSLATIONS_DIR "${CMAKE_CURRENT_BINARY_DIR}/translations")
    set(RPD_QM_FILES)
    foreach(po_file ${RPD_PO_FILES})
        get_filename_component(lang_name "${po_file}" NAME_WE)
        set(qm_file "${RPD_TRANSLATIONS_DIR}/${lang_name}.qm")
        add_custom_command(
            OUTPUT "${qm_file}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${RPD_TRANSLATIONS_DIR}"
            COMMAND "${LRELEASE_EXECUTABLE}" -silent "${po_file}" -qm "${qm_file}"
            DEPENDS "${po_file}"
            VERBATIM
        )
        list(APPEND RPD_QM_FILES "${qm_file}")
    endforeach()
    add_custom_target(rpd_translations ALL DEPENDS ${RPD_QM_FILES})
    add_dependencies(rapid-photo-downloader rpd_translations)
    target_compile_definitions(rapid-photo-downloader PRIVATE
        RPD_TRANSLATIONS_DIR="${RPD_TRANSLATIONS_DIR}")
    install(FILES ${RPD_QM_FILES} DESTINATION share/rapid-photo-downloader/translations)
endif()

# Resource/packaging install rules and built-in icon lookup during development.
target_compile_definitions(rapid-photo-downloader PRIVATE
    RPD_SOURCE_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/python/data")
include(GNUInstallDirs)
install(TARGETS rapid-photo-downloader
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    BUNDLE DESTINATION .)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/python/data/icons/"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor")
if(UNIX)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/clean_desktop.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/clean_desktop.cmake"
        @ONLY)
    set(RPD_DESKTOP_FILE "${CMAKE_CURRENT_BINARY_DIR}/net.damonlynch.RapidPhotoDownloader.desktop")
    add_custom_command(
        OUTPUT "${RPD_DESKTOP_FILE}"
        COMMAND "${CMAKE_COMMAND}"
                "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/python/data/net.damonlynch.RapidPhotoDownloader.desktop.in"
                "-DOUTPUT=${RPD_DESKTOP_FILE}"
                -P "${CMAKE_CURRENT_BINARY_DIR}/clean_desktop.cmake"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/python/data/net.damonlynch.RapidPhotoDownloader.desktop.in"
        VERBATIM)
    add_custom_target(rpd_desktop_file ALL DEPENDS "${RPD_DESKTOP_FILE}")
    add_dependencies(rapid-photo-downloader rpd_desktop_file)
    install(FILES "${RPD_DESKTOP_FILE}" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
endif()

add_executable(rpd-cli src/cli/main.cpp)
target_link_libraries(rpd-cli PRIVATE rpdcore)
install(TARGETS rpd-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

set(CPACK_PACKAGE_NAME "rapid-photo-downloader")
set(CPACK_PACKAGE_VENDOR "Damon Lynch")
set(CPACK_PACKAGE_VERSION "${RPD_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Downloads, renames and backs up photos and videos from cameras, phones, memory cards and other devices")
set(CPACK_PACKAGE_EXECUTABLES "rapid-photo-downloader" "Rapid Photo Downloader")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dist")
set(CPACK_PACKAGE_CONTACT "Damon Lynch <damonlynch@gmail.com>")
set(CPACK_GENERATOR "TGZ")
if(WIN32)
    set(CPACK_GENERATOR "ZIP;NSIS")
    set(CPACK_NSIS_DISPLAY_NAME "Rapid Photo Downloader")
    set(CPACK_NSIS_PACKAGE_NAME "Rapid Photo Downloader")
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
    set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/python/data/icons/256x256/apps/rapid-photo-downloader.png")
elseif(APPLE)
    set(CPACK_GENERATOR "DragNDrop;TGZ")
    set(CPACK_DMG_VOLUME_NAME "Rapid Photo Downloader")
    set(CPACK_DMG_DISABLE_APPLICATIONS_SYMLINK OFF)
endif()
include(CPack)

include(CTest)
if(BUILD_TESTING)
    add_executable(test_rpd_core tests/test_core.cpp)
    target_link_libraries(test_rpd_core PRIVATE rpdcore)
    add_test(NAME core COMMAND test_rpd_core)

    add_executable(test_rpd_download tests/test_download.cpp)
    target_link_libraries(test_rpd_download PRIVATE rpdcore)
    add_test(NAME download COMMAND test_rpd_download)

    add_executable(test_rpd_services tests/test_services.cpp)
    target_link_libraries(test_rpd_services PRIVATE rpdcore)
    add_test(NAME services COMMAND test_rpd_services)
endif()
