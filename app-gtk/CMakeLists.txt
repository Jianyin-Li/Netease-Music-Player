find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4)
pkg_check_modules(ADWAITA REQUIRED IMPORTED_TARGET libadwaita-1)

add_executable(nmp-gtk
    src/main.cpp
    src/Mpris.cpp
    src/Mpris.h
)

set_target_properties(nmp-gtk PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    OUTPUT_NAME "simple-ne-music-gtk"
)

target_link_libraries(nmp-gtk PRIVATE
    nmp-core
    PkgConfig::GTK4
    PkgConfig::ADWAITA
)

target_compile_options(nmp-gtk PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS nmp-gtk RUNTIME DESTINATION bin COMPONENT gtk)
install(FILES
    ${PROJECT_SOURCE_DIR}/data/io.github.jianyin.SimpleNeMusic.Gtk.desktop
    DESTINATION share/applications
    COMPONENT gtk
)
install(FILES
    ${PROJECT_SOURCE_DIR}/data/icons/io.github.jianyin.SimpleNeMusic.Gtk.svg
    DESTINATION share/icons/hicolor/scalable/apps
    COMPONENT gtk
)
