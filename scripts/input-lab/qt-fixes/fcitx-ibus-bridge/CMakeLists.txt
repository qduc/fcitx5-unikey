cmake_minimum_required(VERSION 3.24)
project(FcitxIbusCompatibility LANGUAGES CXX)
find_package(Fcitx5Core 5.1.25 EXACT CONFIG REQUIRED)
find_package(Fcitx5ModuleDBus 5.1.25 EXACT CONFIG REQUIRED)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/config.h" "#pragma once\n")
set(frontend "${FCITX_SOURCE_DIR}/src/frontend")
add_library(ibusfrontend MODULE
    "${frontend}/ibusfrontend/ibusfrontend.cpp"
    "${frontend}/ibusfrontend/gnomeappmonitor.cpp"
    "${frontend}/ibusfrontend/common.cpp"
    "${frontend}/virtualinputcontext/virtualinputcontext.cpp"
    "${frontend}/virtualinputcontext/appmonitor.cpp"
)
set_target_properties(ibusfrontend PROPERTIES CXX_STANDARD 23 CXX_STANDARD_REQUIRED ON)
target_include_directories(ibusfrontend PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${FCITX_SOURCE_DIR}/src/lib"
    "${frontend}/virtualinputcontext"
)
target_link_libraries(ibusfrontend PRIVATE Fcitx5::Core Fcitx5::Module::DBus)
