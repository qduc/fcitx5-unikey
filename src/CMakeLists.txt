add_library(unikey-editing STATIC client-policy.cpp edit-plan.cpp edit-session.cpp)
target_link_libraries(unikey-editing PUBLIC Fcitx5::Utils)
target_include_directories(unikey-editing PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(unikey-composition STATIC composition.cpp unikey-utils.cpp)
target_link_libraries(unikey-composition PUBLIC unikey-lib)
set_target_properties(unikey-editing unikey-composition PROPERTIES POSITION_INDEPENDENT_CODE ON)

set( fcitx_unikey_sources
    unikey-im.cpp
    unikey-state.cpp
    unikey-surrounding-text.cpp
    )

add_fcitx5_addon(unikey ${fcitx_unikey_sources})
target_link_libraries(unikey Fcitx5::Core Fcitx5::Config unikey-composition unikey-editing)
target_include_directories(unikey PRIVATE ${PROJECT_BINARY_DIR})
if (ENABLE_QT)
target_compile_definitions(unikey PRIVATE "-DENABLE_QT")
endif()
install(TARGETS unikey DESTINATION "${CMAKE_INSTALL_LIBDIR}/fcitx5")
fcitx5_translate_desktop_file(unikey.conf.in unikey.conf)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/unikey.conf" DESTINATION "${CMAKE_INSTALL_DATADIR}/fcitx5/inputmethod" COMPONENT config)
configure_file(unikey-addon.conf.in.in unikey-addon.conf.in)
fcitx5_translate_desktop_file("${CMAKE_CURRENT_BINARY_DIR}/unikey-addon.conf.in" unikey-addon.conf)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/unikey-addon.conf" RENAME unikey.conf DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon" COMPONENT config)
