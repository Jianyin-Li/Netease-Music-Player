find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(nmp-qt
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

install(TARGETS nmp-qt RUNTIME DESTINATION bin)
