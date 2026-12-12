cmake_minimum_required(VERSION 3.25)
set(QTBASE_SOURCE "" CACHE PATH "Patched QtBase source tree")
include("${QTBASE_SOURCE}/.cmake.conf")
project(QtNativeWayland VERSION "${QT_REPO_MODULE_VERSION}" LANGUAGES CXX C)

find_package(Qt6 ${PROJECT_VERSION} EXACT CONFIG REQUIRED COMPONENTS BuildInternals)
qt_internal_project_setup()
find_package(Qt6 ${PROJECT_VERSION} EXACT CONFIG REQUIRED COMPONENTS Core CorePrivate Gui GuiPrivate)
find_package(Qt6WaylandScannerTools ${PROJECT_VERSION} EXACT REQUIRED CONFIG)
find_package(Wayland 1.20 REQUIRED COMPONENTS Client Cursor)

set(QT_FEATURE_wayland ON)
set(QT_FEATURE_waylandscanner ON)
# The installed Qt build supplies the auxiliary rendering and shell plugins.
set(QT_FEATURE_wayland_client OFF)
qt_build_repo()
