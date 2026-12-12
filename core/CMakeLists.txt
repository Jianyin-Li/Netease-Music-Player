find_package(Qt6 REQUIRED COMPONENTS Core Network)

# ---------------------------------------------------------------------------
# libmpv: pkg-config name is "mpv" on Debian/Ubuntu; fall back to plain
# find_path/find_library so the build also works on distros without the .pc.
# ---------------------------------------------------------------------------
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(MPV IMPORTED_TARGET mpv)
endif()

if(TARGET PkgConfig::MPV)
    set(NMP_MPV_TARGET PkgConfig::MPV)
else()
    find_path(NMP_MPV_INCLUDE_DIR NAMES mpv/client.h)
    find_library(NMP_MPV_LIBRARY NAMES mpv libmpv)
    if(NOT NMP_MPV_INCLUDE_DIR OR NOT NMP_MPV_LIBRARY)
        message(FATAL_ERROR
            "libmpv not found. Install libmpv-dev (Debian/Ubuntu) or mpv-libs-devel (Fedora).")
    endif()
    add_library(nmp-mpv INTERFACE)
    target_include_directories(nmp-mpv INTERFACE ${NMP_MPV_INCLUDE_DIR})
    target_link_libraries(nmp-mpv INTERFACE ${NMP_MPV_LIBRARY})
    set(NMP_MPV_TARGET nmp-mpv)
endif()

add_library(nmp-core STATIC
    src/ConfigService.cpp
    src/Core.cpp
    src/IoExecutor.cpp
    src/Lyric.cpp
    src/MpvPlayer.cpp
    src/MusicService.cpp
    src/QrCode.cpp
    ${PROJECT_SOURCE_DIR}/third_party/qrcodegen/qrcodegen.cpp
)

set_target_properties(nmp-core PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(nmp-core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${PROJECT_SOURCE_DIR}/third_party/QCloudMusicApi/QCloudMusicApi
        ${PROJECT_SOURCE_DIR}/third_party/qrcodegen
)

target_link_libraries(nmp-core
    PUBLIC
        Qt6::Core
        Qt6::Network
        Threads::Threads
    PRIVATE
        QCloudMusicApi
        ${NMP_MPV_TARGET}
)

target_compile_options(nmp-core PRIVATE -Wall -Wextra -Wpedantic)
