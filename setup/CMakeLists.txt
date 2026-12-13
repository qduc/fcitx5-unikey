find_package(Qt6 REQUIRED COMPONENTS Widgets DBus)
add_executable(unikeyplus-setup main.cpp controller.cpp guidance.cpp)
target_compile_features(unikeyplus-setup PRIVATE cxx_std_20)
target_link_libraries(unikeyplus-setup PRIVATE Qt6::Widgets Qt6::DBus)
install(TARGETS unikeyplus-setup DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES unikeyplus-setup.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

add_executable(test-unikeyplus-setup EXCLUDE_FROM_ALL testguidance.cpp guidance.cpp)
target_compile_features(test-unikeyplus-setup PRIVATE cxx_std_20)
target_link_libraries(test-unikeyplus-setup PRIVATE Qt6::Core)
add_custom_target(check-unikeyplus-setup
    COMMAND test-unikeyplus-setup
    DEPENDS test-unikeyplus-setup)
