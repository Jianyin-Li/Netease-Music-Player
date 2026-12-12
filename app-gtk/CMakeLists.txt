find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM4 REQUIRED IMPORTED_TARGET gtkmm-4.0)

add_executable(nmp-gtk
    src/MainWindow.cpp
    src/MainWindow.h
    src/main.cpp
)

set_target_properties(nmp-gtk PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

target_include_directories(nmp-gtk PRIVATE src)

target_link_libraries(nmp-gtk PRIVATE
    nmp-core
    PkgConfig::GTKMM4
)

target_compile_options(nmp-gtk PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS nmp-gtk RUNTIME DESTINATION bin)
