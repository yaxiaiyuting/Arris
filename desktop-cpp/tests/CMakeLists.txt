set(ARRIS_TEST_SANDBOX_ROOT "${CMAKE_CURRENT_BINARY_DIR}/_test_env")

function(arris_add_test target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE
        arris_core
        Qt6::Core
        Qt6::Test
        arris_warnings
        ${ARGN}
    )
    add_test(NAME ${target_name} COMMAND ${target_name})
    set(_sandbox "${ARRIS_TEST_SANDBOX_ROOT}/${target_name}")
    set_tests_properties(${target_name} PROPERTIES
        ENVIRONMENT
            "HOME=${_sandbox}/home;XDG_CONFIG_HOME=${_sandbox}/config;XDG_DATA_HOME=${_sandbox}/data;XDG_CACHE_HOME=${_sandbox}/cache;DBUS_SESSION_BUS_ADDRESS=;ARRIS_AUDIO_NULL=1;QT_QPA_PLATFORM=offscreen"
    )
endfunction()

arris_add_test(test_queue_eq test_queue_eq.cpp)
arris_add_test(test_lyrics test_lyrics.cpp)
arris_add_test(test_storage_stats test_storage_stats.cpp)
arris_add_test(test_providers_crypto test_providers_crypto.cpp arris_providers Qt6::Gui Qt6::Network Qt6::WebSockets)
arris_add_test(test_bili_together test_bili_together.cpp arris_providers Qt6::Gui Qt6::Network Qt6::WebSockets)
arris_add_test(test_desktop_updater test_desktop_updater.cpp arris_providers Qt6::Gui Qt6::Network Qt6::WebSockets)
arris_add_test(test_audio_mpris test_audio_mpris.cpp arris_audio arris_providers Qt6::Gui Qt6::Network Qt6::WebSockets)
arris_add_test(test_playback_controller test_playback_controller.cpp arris_audio arris_providers Qt6::Gui Qt6::Network Qt6::WebSockets)
arris_add_test(test_ui_smoke test_ui_smoke.cpp arris_ui arris_audio arris_providers Qt6::Widgets Qt6::Gui Qt6::Svg Qt6::Network Qt6::WebSockets)
target_sources(test_ui_smoke PRIVATE ../resources/resources.qrc)
arris_add_test(test_e2e_local_audio test_e2e_local_audio.cpp arris_audio arris_providers Qt6::Gui Qt6::Network Qt6::WebSockets)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # The mobile view and import/network policies are portable Qt. Use the
    # existing null-output audio fixture, without pretending to test AVPlayer.
    arris_add_test(test_apple_mobile test_apple_mobile.cpp
        arris_ui arris_audio arris_providers Qt6::Widgets Qt6::Gui Qt6::Svg
        Qt6::Network Qt6::WebSockets Qt6::Concurrent)
    target_sources(test_apple_mobile PRIVATE
        ../resources/resources.qrc
        ../src/apple/AppleMediaSource.cpp
        ../src/apple/MobileFiles.cpp
        ../src/apple/MobileWindow.cpp
    )
endif()

# Optional manual live public API smoke binary (NOT built in ALL, NOT part of offline ctest)
add_executable(arris-live-smoke EXCLUDE_FROM_ALL live_smoke.cpp)
target_link_libraries(arris-live-smoke PRIVATE
    arris_providers
    arris_core
    arris_warnings
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::WebSockets
)
