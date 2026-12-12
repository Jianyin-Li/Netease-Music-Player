cmake_minimum_required(VERSION 3.21)

project(SimpleNeMusic
    VERSION 0.2.0
    DESCRIPTION "Simple NE Music: Qt + GTK frontends over a shared core"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "" FORCE)
endif()

option(NMP_BUILD_QT_APP   "Build the Qt frontend (primary target)" ON)
option(NMP_BUILD_GTK_APP  "Build the GTK/libadwaita frontend" OFF)
option(NMP_BUILD_TUI      "Build the FTXUI maintenance tool" OFF)

include(CTest)
find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# Third-party: QCloudMusicApi (Qt C++ port of NeteaseCloudMusicApi)
#
# Only the library is used: tests pull in libqrencode, which the player does
# not need. Keep it static so the frontends have no extra runtime dependency.
# ---------------------------------------------------------------------------
set(QCLOUDMUSICAPI_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(QCLOUDMUSICAPI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/QCloudMusicApi EXCLUDE_FROM_ALL)

add_subdirectory(core)

if(NMP_BUILD_QT_APP)
    add_subdirectory(app-qt)
endif()

if(NMP_BUILD_GTK_APP)
    add_subdirectory(app-gtk)
endif()

if(NMP_BUILD_TUI)
    add_subdirectory(tool-tui)
endif()

# ---------------------------------------------------------------------------
# Packaging: one .deb per frontend, sharing the same core build.
#   simple-ne-music       -> Qt main build
#   simple-ne-music-gtk   -> GTK/GNOME build
# Dependencies are computed with dpkg-shlibdeps (needs dpkg-dev at build time).
# ---------------------------------------------------------------------------
set(_nmp_components "")
if(NMP_BUILD_QT_APP)
    list(APPEND _nmp_components qt)
endif()
if(NMP_BUILD_GTK_APP)
    list(APPEND _nmp_components gtk)
endif()

if(_nmp_components)
    set(CPACK_GENERATOR "DEB")
    set(CPACK_PACKAGE_NAME "simple-ne-music")
    set(CPACK_PACKAGE_VENDOR "Jianyin Li")
    set(CPACK_PACKAGE_CONTACT "Jianyin Li <lixiaotumail@163.com>")
    set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Simple NE Music（Qt / GTK 双前端，共享 Core）")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEB_COMPONENT_INSTALL ON)
    set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_QT_PACKAGE_NAME "simple-ne-music")
    set(CPACK_DEBIAN_GTK_PACKAGE_NAME "simple-ne-music-gtk")
    set(CPACK_COMPONENT_QT_DISPLAY_NAME "Simple NE Music（Qt）")
    set(CPACK_COMPONENT_GTK_DISPLAY_NAME "Simple NE Music（GTK）")
    set(CPACK_COMPONENTS_ALL ${_nmp_components})
    include(CPack)
endif()
