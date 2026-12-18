add_library(unikey-composition STATIC composition.cpp unikey-utils.cpp)
target_link_libraries(unikey-composition PUBLIC unikey-lib viet-editing)
set_target_properties(unikey-composition PROPERTIES POSITION_INDEPENDENT_CODE ON)

set( fcitx_unikey_sources
    unikey-im.cpp
    unikey-state.cpp
    unikey-navigation.cpp
    unikey-surrounding-text.cpp
    )

set(unikey_addon unikey)
if (ENABLE_QDUC)
    set(unikey_addon unikey-qduc)
endif()

add_fcitx5_addon(${unikey_addon} ${fcitx_unikey_sources})
target_link_libraries(${unikey_addon} Fcitx5::Core Fcitx5::Config unikey-composition viet-vni)
target_include_directories(${unikey_addon} PRIVATE ${PROJECT_BINARY_DIR})
if (ENABLE_QT)
    target_compile_definitions(${unikey_addon} PRIVATE ENABLE_QT)
endif()
if (ENABLE_QDUC)
    target_compile_definitions(${unikey_addon} PRIVATE ENABLE_QDUC)
    configure_file(unikey-qduc.conf.in unikey-qduc.conf COPYONLY)
    configure_file(unikey-qduc-addon.conf.in unikey-qduc-addon.conf @ONLY)
else()
    fcitx5_translate_desktop_file(unikey.conf.in unikey.conf)
    configure_file(unikey-addon.conf.in.in unikey-addon.conf.in)
    fcitx5_translate_desktop_file("${CMAKE_CURRENT_BINARY_DIR}/unikey-addon.conf.in" unikey-addon.conf)
endif()
if(UNIKEY_USER_INSTALL)
    configure_file(UserOverride.cmake.in UserOverride.cmake @ONLY)
    install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/UserOverride.cmake")
    add_custom_target(rollback
        COMMAND "${CMAKE_COMMAND}" -DROLLBACK=ON -P "${CMAKE_CURRENT_BINARY_DIR}/UserOverride.cmake"
        VERBATIM)
    return()
endif()

install(TARGETS ${unikey_addon} DESTINATION "${CMAKE_INSTALL_LIBDIR}/fcitx5")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${unikey_addon}.conf" DESTINATION "${CMAKE_INSTALL_DATADIR}/fcitx5/inputmethod" COMPONENT config)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${unikey_addon}-addon.conf" RENAME "${unikey_addon}.conf" DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon" COMPONENT config)
