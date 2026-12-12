find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(nmp-qt
    src/LoginDialog.cpp
    src/LoginDialog.h
    src/MainWindow.cpp
    src/MainWindow.h
    src/main.cpp
)

set_target_properties(nmp-qt PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    AUTOMOC ON
)

target_link_libraries(nmp-qt PRIVATE
    nmp-core
    Qt6::Widgets
)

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
    ${PROJECT_SOURCE_DIR}/data/org.nmp.NeteaseMusicPlayer.desktop
    DESTINATION share/applications
    COMPONENT qt
)
install(FILES
    ${PROJECT_SOURCE_DIR}/data/icons/org.nmp.NeteaseMusicPlayer.svg
    DESTINATION share/icons/hicolor/scalable/apps
    COMPONENT qt
)
