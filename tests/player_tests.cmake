# The player's tests: logic on its own, and libmpv against a fake station on 127.0.0.1. Those
# that need libmpv skip when it is missing. Real stations only with RADIOBOX_NETWORK_TESTS=1.
set(RADIOBOX_PLAYER_TESTS
    tst_player_artwork
    tst_player_metadata
    tst_player_playlist
    tst_player_sound
    tst_player_timers
    tst_player_state
    tst_player_recorder
    tst_player_visualizer
    tst_player_uninterrupted
    tst_player_network
)
# The fake station and the test sounds, shared by the tests.
add_library(radiobox_player_testing STATIC player_fake_station.cpp player_fake_station.h player_measure.h)
target_link_libraries(radiobox_player_testing PUBLIC radiobox_player Qt6::Network Qt6::Test)
target_compile_definitions(radiobox_player_testing PRIVATE
    RADIOBOX_PLAYER_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/player")
set_target_properties(radiobox_player_testing PROPERTIES CXX_CLANG_TIDY "")

foreach(test IN LISTS RADIOBOX_PLAYER_TESTS)
    radiobox_add_test(${test} radiobox_player radiobox_player_testing)
    set_tests_properties(${test} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP   : ")
endforeach()
# The adapters' test plays the fake station too.
target_link_libraries(tst_ui_adapters PRIVATE radiobox_player_testing)
target_compile_definitions(tst_player_visualizer PRIVATE
    RADIOBOX_LIBMPV_RECIPE="${PROJECT_SOURCE_DIR}/packaging/player/build-libmpv.sh")
set_tests_properties(tst_player_state tst_player_recorder tst_player_visualizer tst_player_uninterrupted
    tst_player_network
    PROPERTIES TIMEOUT 240)

# A sweep over real stations by hand (tests/player_probe.cpp); never run by ctest.
qt_add_executable(player_probe player_probe.cpp)
radiobox_set_warnings(player_probe)
set_target_properties(player_probe PROPERTIES CXX_CLANG_TIDY "")
target_link_libraries(player_probe PRIVATE radiobox_player radiobox_player_testing)

# The desktop's media controls (MPRIS) and wake watching, from radiobox_platform. With
# dbus-daemon installed they also run against a private bus of their own.
get_property(radiobox_have_mpris GLOBAL PROPERTY RADIOBOX_HAVE_MPRIS)
if(radiobox_have_mpris)
    radiobox_add_test(tst_player_mpris radiobox_platform)
endif()
