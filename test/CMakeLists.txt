
configure_file(testdir.h.in ${CMAKE_CURRENT_BINARY_DIR}/testdir.h @ONLY)
include_directories(${CMAKE_CURRENT_BINARY_DIR})

function(add_unikey_test name)
    add_test(NAME ${name} COMMAND ${name})
    add_test(NAME ${name}-immediate COMMAND ${name})
    set_tests_properties(${name}-immediate PROPERTIES
        ENVIRONMENT "FCITX_UNIKEY_TEST_FORCE_IMMEDIATE_COMMIT=1")
endfunction()


add_subdirectory(addon)
add_subdirectory(inputmethod)
add_executable(testunikey testunikey.cpp)
target_link_libraries(testunikey unikey-lib Fcitx5::Core Fcitx5::Module::TestFrontend)
add_dependencies(testunikey unikey copy-addon copy-im)
add_unikey_test(testunikey)

add_executable(testsurroundingtext testsurroundingtext.cpp)
target_link_libraries(testsurroundingtext Fcitx5::Core Fcitx5::Module::TestFrontend)
add_dependencies(testsurroundingtext unikey copy-addon copy-im)
add_unikey_test(testsurroundingtext)

add_executable(testfirefox testfirefox.cpp)
target_link_libraries(testfirefox Fcitx5::Core Fcitx5::Module::TestFrontend)
add_dependencies(testfirefox unikey copy-addon copy-im)
add_unikey_test(testfirefox)

add_executable(testdelivery testdelivery.cpp)
target_link_libraries(testdelivery Fcitx5::Core)
add_dependencies(testdelivery unikey copy-addon copy-im)
foreach(scenario IN ITEMS delayed-report delayed-shift reordered-report surplus-backspace
                          chrome-delayed electron-delayed ibus-delayed-report wayland-delayed-report
                          ozone-field-change ozone-focus-change ozone-reset ozone-corrected-caret
                          ozone-editing ozone-interrupt
                          delayed-direct-append direct-confirmed-caret-move direct-changed-before-confirmation
                          late-initial-unverified late-initial-prefilled late-initial-caret-moved
                          late-initial-caret-reversed late-initial-cleared late-initial-shortened
                          late-initial-caret late-initial-replacement late-initial-prefix late-prefix-replacement
                          gtk4-ibus-selection gtk4-dbus-selection compose-replacement telex-replacement
                          boundary-backspace native-backspace-space native-backspace-letter
                          native-backspace-burst native-backspace-text-first
                          native-backspace-caret-first native-backspace-empty-field
                          native-backspace-stale-tone native-backspace-coalesced
                          native-backspace-slow native-backspace-acknowledged native-backspace-unreported
                          native-backspace-rewrite native-backspace-rewrite-split
                          native-backspace-rewrite-partial native-backspace-rewrite-changed
                          native-backspace-early-removal native-backspace-early-burst
                          native-backspace-early-append native-backspace-lost-capability
                          native-backspace-word native-backspace-reset native-backspace-field-change
                          keypad field-reset navigation caret-move
                          delayed-before-suffix vni-inside-word changed-word
                          prefix-before-caret contenteditable-space
                          changed-word-append changed-word-backspace
                          changed-before-confirmation stale-after-switch
                          fresh-after-switch delayed-same-width wayland-same-width changed-before-backspace
                          delayed-caret caret-move-and-type confirmed-caret-move
                          typing-during-caret-delay replace-after-caret-delay
                          caret-move-and-backspace changed-context changed-context-after-move
                          replacement-then-old-report caret-delay-timeout caret-delay-then-prefix
                          guard-reordered-different-caret guard-prefix-with-suffix replacement-before-word
                          guard-normalized-prefix guard-advancing-prefix
                          guard-previous-spelling-replaced guard-chained-rewrite-replaced
                          guard-chained-prior-replaced guard-chained-prior-confirmed
                          guard-chained-prior-prefix guard-same-word-new-context guard-same-word-new-suffix
                          guard-move-prefix-backspace delayed-burst delayed-shape-then-tone
                          vscode-intervening-space vscode-coalesced-emoji
                          vscode-stale-boundary vscode-stale-boundary-echo vscode-phantom-origin
                          vscode-consumed vscode-native-backspace vscode-fresh
                          vscode-switch vscode-coalesced-grapheme vscode-late-echo
                          vscode-switch-password password-drops-preedit native-backspace-switch
                          switch-while-waiting native-backspace-preedit
                          vscode-nav vscode-home vscode-emoji vscode-intermediate vscode-interrupted
                          vscode-coalesced vscode-edge vscode-reordered vscode-unknown vscode-prefix
                          vscode-local-end vscode-transient vscode-private
                          vscode-retone vscode-default vscode-immediate vscode-other-id
                          preedit-list preedit-list-exact preedit-list-office preedit-list-code
                          overlapping-tones shortened-word-delayed-boundary guard-shortened-word-delayed-boundary
                          shortened-word-repeated-report delayed-folded-boundary previous-spelling-caret delayed-raw-restore unconfirmed-literal
                          buffered-space guard-buffered-space delayed-buffered-space
                          replaced-while-waiting replaced-after-literal
                          firefox-wayland-location firefox-dbus firefox-ibus firefox-preedit-capability-drop
                          firefox-standalone-capability-drop firefox-stale-preedit electron-password)
    add_test(NAME testdelivery-${scenario} COMMAND testdelivery ${scenario})
endforeach()
set_tests_properties(testdelivery-reordered-report testdelivery-delayed-burst PROPERTIES TIMEOUT 5)

add_executable(testkeyhandling testkeyhandling.cpp)
target_link_libraries(testkeyhandling Fcitx5::Core Fcitx5::Module::TestFrontend)
add_dependencies(testkeyhandling unikey copy-addon copy-im)
add_unikey_test(testkeyhandling)

add_executable(testcomposer testcomposer.cpp)
target_include_directories(testcomposer PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(testcomposer PRIVATE unikey-composition)
add_test(NAME testcomposer COMMAND testcomposer)
