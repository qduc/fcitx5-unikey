cmake_minimum_required(VERSION 3.24)
project(QtIbusPlugin LANGUAGES CXX)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.12.1 EXACT REQUIRED COMPONENTS Core Gui DBus)
find_package(Qt6GuiPrivate 6.12.1 EXACT CONFIG REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(XKB REQUIRED IMPORTED_TARGET xkbcommon)

add_library(ibusplatforminputcontextplugin MODULE
    "${IBUS_SOURCE_DIR}/main.cpp"
    "${IBUS_SOURCE_DIR}/qibusinputcontextproxy.cpp"
    "${IBUS_SOURCE_DIR}/qibusplatforminputcontext.cpp"
    "${IBUS_SOURCE_DIR}/qibusproxy.cpp"
    "${IBUS_SOURCE_DIR}/qibusproxyportal.cpp"
    "${IBUS_SOURCE_DIR}/qibustypes.cpp"
)
target_link_libraries(ibusplatforminputcontextplugin PRIVATE
    Qt6::Core Qt6::Gui Qt6::DBus Qt6::GuiPrivate PkgConfig::XKB
)
set_target_properties(ibusplatforminputcontextplugin PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/platforminputcontexts"
)
