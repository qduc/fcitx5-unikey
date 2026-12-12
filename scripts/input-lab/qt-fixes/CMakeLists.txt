cmake_minimum_required(VERSION 3.24)
project(QtIbusPlugin LANGUAGES CXX)
set(CMAKE_AUTOMOC ON)
set(QT_IBUS_MAJOR 6 CACHE STRING "Qt major version of the IBus plugin source")
if(QT_IBUS_MAJOR STREQUAL "5")
    find_package(Qt5 5.15.18 EXACT REQUIRED COMPONENTS Core Gui DBus XkbCommonSupport)
elseif(QT_IBUS_MAJOR STREQUAL "6")
    find_package(Qt6 6.12.1 EXACT REQUIRED COMPONENTS Core Gui DBus)
    find_package(Qt6GuiPrivate 6.12.1 EXACT CONFIG REQUIRED)
else()
    message(FATAL_ERROR "QT_IBUS_MAJOR must be 5 or 6")
endif()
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
    Qt${QT_IBUS_MAJOR}::Core Qt${QT_IBUS_MAJOR}::Gui Qt${QT_IBUS_MAJOR}::DBus
    Qt${QT_IBUS_MAJOR}::GuiPrivate PkgConfig::XKB
)
if(QT_IBUS_MAJOR STREQUAL "5")
    target_link_libraries(ibusplatforminputcontextplugin PRIVATE Qt5::XkbCommonSupportPrivate)
endif()
set_target_properties(ibusplatforminputcontextplugin PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/platforminputcontexts"
)
