find_package(Qt6 REQUIRED COMPONENTS Widgets DBus)
add_executable(unikey-qduc-setup main.cpp controller.cpp guidance.cpp)
target_compile_features(unikey-qduc-setup PRIVATE cxx_std_20)
target_link_libraries(unikey-qduc-setup PRIVATE Qt6::Widgets Qt6::DBus)
install(TARGETS unikey-qduc-setup DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES unikey-qduc-setup.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

add_executable(test-unikey-qduc-setup EXCLUDE_FROM_ALL testguidance.cpp guidance.cpp)
target_compile_features(test-unikey-qduc-setup PRIVATE cxx_std_20)
target_link_libraries(test-unikey-qduc-setup PRIVATE Qt6::Core)
add_custom_target(check-unikey-qduc-setup
    COMMAND test-unikey-qduc-setup
    DEPENDS test-unikey-qduc-setup)
