cmake_minimum_required(VERSION 3.6)

project(fcitx5-unikey VERSION 5.1.13)

option(ENABLE_QDUC "Build the side-by-side UniKey (qduc) addon and setup assistant" OFF)
option(ENABLE_IBUS "Build native IBus input method" OFF)

# A fresh development build overrides only the current account's Fcitx addon.
set(UNIKEY_USER_INSTALL OFF)
if(NOT ENABLE_QDUC AND NOT ENABLE_IBUS AND NOT "$ENV{HOME}" STREQUAL "")
    if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
        set(CMAKE_INSTALL_PREFIX "$ENV{HOME}/.local" CACHE PATH "Install prefix" FORCE)
    endif()
    if(CMAKE_INSTALL_PREFIX STREQUAL "$ENV{HOME}/.local")
        set(UNIKEY_USER_INSTALL ON)
    endif()
endif()

set(REQUIRED_FCITX_VERSION 5.1.13)
find_package(ECM 1.0.0 REQUIRED)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/cmake" ${CMAKE_MODULE_PATH})
include(FeatureSummary)
include(GNUInstallDirs)
include(ECMUninstallTarget)

# Fix RPATH issues during install
set(CMAKE_SKIP_BUILD_RPATH FALSE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR};\$ORIGIN")


option(ENABLE_QT "Enable Qt based macro editor" On)
option(ENABLE_TEST "Build Test" On)
option(ENABLE_COVERAGE "Build the project with gcov support (Need ENABLE_TEST=On)" Off)

if(ENABLE_QDUC)
    # Standalone distribution profile. Do not install upstream-owned files.
    set(ENABLE_QT OFF)
    set(ENABLE_TEST OFF)
    set(ENABLE_IBUS OFF)
    set(CMAKE_SKIP_RPATH TRUE)
    set(UNIKEY_DOMAIN fcitx5-unikey-qduc)
else()
    set(UNIKEY_DOMAIN fcitx5-unikey)
endif()

find_package(PkgConfig REQUIRED)
find_package(Fcitx5Core ${REQUIRED_FCITX_VERSION} REQUIRED)
if(ENABLE_TEST)
    find_package(Fcitx5Module REQUIRED COMPONENTS TestFrontend)
endif()
find_package(Gettext REQUIRED)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include("${FCITX_INSTALL_CMAKECONFIG_DIR}/Fcitx5Utils/Fcitx5CompilerSettings.cmake")
add_definitions(-DFCITX_GETTEXT_DOMAIN=\"${UNIKEY_DOMAIN}\")
add_definitions(-DQT_NO_KEYWORDS)
fcitx5_add_i18n_definition()

if (ENABLE_QT)
  set(QT_MAJOR_VERSION 6)
  find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
  find_package(Fcitx5Qt${QT_MAJOR_VERSION}WidgetsAddons 5.0.12 REQUIRED)
  add_subdirectory(macro-editor)
  add_subdirectory(keymap-editor)
endif (ENABLE_QT)

if(NOT ENABLE_QDUC AND NOT UNIKEY_USER_INSTALL)
    add_subdirectory(po)
endif()
add_subdirectory(unikey)
if(ENABLE_TEST)
    enable_testing()
endif()
add_subdirectory(core)
add_subdirectory(vni)
add_subdirectory(src)
if(ENABLE_QDUC)
    add_subdirectory(setup)
elseif(NOT UNIKEY_USER_INSTALL)
    add_subdirectory(data)
endif()
if(ENABLE_IBUS)
    add_subdirectory(ibus)
endif()

if (ENABLE_TEST)
    add_subdirectory(test)

    if (ENABLE_COVERAGE)
        add_custom_target(coverage
                        COMMAND "${CMAKE_CTEST_COMMAND}"
                        COMMAND lcov --gcov-tool "${GCOV_TOOL}" --no-external --capture --directory ./ -b "${CMAKE_CURRENT_SOURCE_DIR}" --output-file coverage.info
                        COMMAND genhtml coverage.info --output-directory "coverage_pages"
                        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    endif()
endif ()

if(NOT ENABLE_QDUC AND NOT UNIKEY_USER_INSTALL)
    fcitx5_translate_desktop_file(org.fcitx.Fcitx5.Addon.Unikey.metainfo.xml.in
        org.fcitx.Fcitx5.Addon.Unikey.metainfo.xml XML)

    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/org.fcitx.Fcitx5.Addon.Unikey.metainfo.xml" DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
endif()

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
