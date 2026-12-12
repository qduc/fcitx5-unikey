pkg_check_modules(IBUS REQUIRED IMPORTED_TARGET ibus-1.0>=1.5.11)

add_executable(ibus-engine-fcitx5-unikey engine.cpp)
target_link_libraries(ibus-engine-fcitx5-unikey PRIVATE PkgConfig::IBUS unikey-composition viet-vni)
target_include_directories(ibus-engine-fcitx5-unikey PRIVATE "${PROJECT_SOURCE_DIR}/src")

set(IBUS_ENGINE_EXEC "${CMAKE_INSTALL_FULL_LIBEXECDIR}/ibus-engine-fcitx5-unikey")
configure_file(component.xml.in fcitx5-unikey.xml @ONLY)
install(TARGETS ibus-engine-fcitx5-unikey RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/fcitx5-unikey.xml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/ibus/component")

if(ENABLE_TEST)
    find_program(IBUS_DAEMON ibus-daemon)
    find_program(DBUS_RUN_SESSION dbus-run-session)
    if(IBUS_DAEMON AND DBUS_RUN_SESSION)
        add_executable(testibus testibus.cpp)
        target_link_libraries(testibus PRIVATE PkgConfig::IBUS)
        target_compile_features(testibus PRIVATE cxx_std_17)

        set(IBUS_ENGINE_EXEC "$<TARGET_FILE:ibus-engine-fcitx5-unikey>")
        configure_file(component.xml.in test-component.xml.in @ONLY)
        set(IBUS_TEST_COMPONENTS "${CMAKE_CURRENT_BINARY_DIR}/components/$<CONFIG>")
        file(GENERATE OUTPUT "${IBUS_TEST_COMPONENTS}/fcitx5-unikey.xml"
             INPUT "${CMAKE_CURRENT_BINARY_DIR}/test-component.xml.in")

        add_test(NAME testibus COMMAND "${DBUS_RUN_SESSION}" --
                 sh "${CMAKE_CURRENT_SOURCE_DIR}/test-daemon.sh"
                 "${IBUS_DAEMON}" "${IBUS_TEST_COMPONENTS}" "$<TARGET_FILE:testibus>")
        set_tests_properties(testibus PROPERTIES TIMEOUT 30 ENVIRONMENT "G_DEBUG=fatal-criticals")
    endif()
endif()
