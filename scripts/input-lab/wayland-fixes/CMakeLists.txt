cmake_minimum_required(VERSION 3.24)
project(FcitxWaylandIMCompatibility LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
find_package(Fcitx5Core 5.1.25 EXACT CONFIG REQUIRED)
find_package(Fcitx5ModuleWayland 5.1.25 EXACT CONFIG REQUIRED)
find_package(ECM REQUIRED CONFIG)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
find_package(Wayland REQUIRED COMPONENTS Client)
find_package(WaylandScanner REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(XKBCommon REQUIRED IMPORTED_TARGET xkbcommon)
set(USE_SYSTEM_PLASMA_WAYLAND_PROTOCOLS OFF)
set(protocol_components core input-method input-method-v2
    plasma-window-management wlr-foreign-toplevel-management-unstable-v1
    ext-foreign-toplevel-list cosmic-toplevel-info-unstable-v1)
foreach(component IN LISTS protocol_components)
  add_subdirectory("${FCITX_SOURCE_DIR}/src/lib/fcitx-wayland/${component}" "${component}")
endforeach()
set(frontend "${FCITX_SOURCE_DIR}/src/frontend")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/config.h" "#pragma once\n")
add_subdirectory("${frontend}/virtualinputcontext" virtualinputcontext)
target_include_directories(virtualinputcontext PRIVATE
  "${FCITX_SOURCE_DIR}/src/lib" "${CMAKE_CURRENT_BINARY_DIR}")
foreach(version IN ITEMS 1 3)
  ecm_add_wayland_client_protocol(protocol_sources
    PROTOCOL "${WAYLAND_PROTOCOLS_PKGDATADIR}/unstable/text-input/text-input-unstable-v${version}.xml"
    BASENAME "text-input-unstable-v${version}")
endforeach()
add_library(waylandim MODULE
  "${frontend}/waylandim/waylandim.cpp"
  "${frontend}/waylandim/waylandimserverbase.cpp"
  "${frontend}/waylandim/waylandimserver.cpp"
  "${frontend}/waylandim/waylandimserverv2.cpp"
  "${frontend}/waylandim/plasmaappmonitor.cpp"
  "${frontend}/waylandim/wlrappmonitor.cpp"
  "${frontend}/waylandim/cosmicappmonitor.cpp"
  ${protocol_sources})
target_include_directories(waylandim PRIVATE "${CMAKE_CURRENT_BINARY_DIR}"
  "${FCITX_SOURCE_DIR}/src/lib")
target_link_libraries(waylandim PRIVATE Fcitx5::Core Fcitx5::Module::Wayland
  Wayland::Client PkgConfig::XKBCommon virtualinputcontext
  Fcitx5::Wayland::Core Fcitx5::Wayland::InputMethod Fcitx5::Wayland::InputMethodV2
  Fcitx5::Wayland::PlasmaWindowManagement Fcitx5::Wayland::WLRForeignToplevelManagement
  Fcitx5::Wayland::ExtForeignToplevelList Fcitx5::Wayland::CosmicToplevelInfo)
