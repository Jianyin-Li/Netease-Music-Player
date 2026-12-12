cmake_minimum_required(VERSION 3.21)

project(NeteaseMusicPlayer
    VERSION 0.1.0
    DESCRIPTION "Netease Cloud Music player: Qt + GTK frontends over a shared core"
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
