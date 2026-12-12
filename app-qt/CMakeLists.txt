find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(NMP_QT_MPRIS_SOURCES "")
if(UNIX AND NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    list(APPEND NMP_QT_MPRIS_SOURCES src/Mpris.cpp src/Mpris.h)
endif()

add_executable(nmp-qt
    src/LoginDialog.cpp
    src/LoginDialog.h
    src/MainWindow.cpp
    src/MainWindow.h
    src/main.cpp
    ${NMP_QT_MPRIS_SOURCES}
)

set_target_properties(nmp-qt PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    AUTOMOC ON
    OUTPUT_NAME "simple-ne-music"
)

target_link_libraries(nmp-qt PRIVATE
    nmp-core
    Qt6::Widgets
)

if(UNIX AND NOT APPLE)
    target_link_libraries(nmp-qt PRIVATE Qt6::DBus)
    target_compile_definitions(nmp-qt PRIVATE NMP_HAS_MPRIS=1)
endif()

target_compile_options(nmp-qt PRIVATE -Wall -Wextra -Wpedantic)

# Headless smoke test: no display, no network. Keeps a broken libmpv or a
# missing platform plugin from shipping unnoticed.
add_test(NAME nmp-qt-selftest COMMAND nmp-qt --self-test)
set_tests_properties(nmp-qt-selftest PROPERTIES
    ENVIRONMENT "NMP_CONFIG_PATH=${CMAKE_CURRENT_BINARY_DIR}/selftest-config.json"
    TIMEOUT 30
)

install(TARGETS nmp-qt RUNTIME DESTINATION bin COMPONENT qt)
install(FILES
    ${PROJECT_SOURCE_DIR}/data/io.github.jianyin.SimpleNeMusic.desktop
    DESTINATION share/applications
    COMPONENT qt
)
install(FILES
    ${PROJECT_SOURCE_DIR}/data/icons/io.github.jianyin.SimpleNeMusic.svg
    DESTINATION share/icons/hicolor/scalable/apps
    COMPONENT qt
)
