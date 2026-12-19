# The player's tests: logic on its own, and libmpv against a fake station on 127.0.0.1. Those
# that need libmpv skip when it is missing. Real stations only with RADIOBIRD_NETWORK_TESTS=1.
set(RADIOBIRD_PLAYER_TESTS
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
add_library(radiobird_player_testing STATIC player_fake_station.cpp player_fake_station.h player_measure.h)
target_link_libraries(radiobird_player_testing PUBLIC radiobird_player Qt6::Network Qt6::Test)
target_compile_definitions(radiobird_player_testing PRIVATE
    RADIOBIRD_PLAYER_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data/player")
set_target_properties(radiobird_player_testing PROPERTIES CXX_CLANG_TIDY "")

foreach(test IN LISTS RADIOBIRD_PLAYER_TESTS)
    radiobird_add_test(${test} radiobird_player radiobird_player_testing)
    set_tests_properties(${test} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP   : ")
endforeach()
# The adapters' test plays the fake station too.
target_link_libraries(tst_ui_adapters PRIVATE radiobird_player_testing)
target_compile_definitions(tst_player_visualizer PRIVATE
    RADIOBIRD_LIBMPV_RECIPE="${PROJECT_SOURCE_DIR}/packaging/player/build-libmpv.sh")
set_tests_properties(tst_player_state tst_player_recorder tst_player_visualizer tst_player_uninterrupted
    tst_player_network
    PROPERTIES TIMEOUT 240)

# A sweep over real stations by hand (tests/player_probe.cpp); never run by ctest.
qt_add_executable(player_probe player_probe.cpp)
radiobird_set_warnings(player_probe)
set_target_properties(player_probe PROPERTIES CXX_CLANG_TIDY "")
target_link_libraries(player_probe PRIVATE radiobird_player radiobird_player_testing)

# The desktop's media controls (MPRIS) and wake watching, from radiobird_platform. With
# dbus-daemon installed they also run against a private bus of their own.
get_property(radiobird_have_mpris GLOBAL PROPERTY RADIOBIRD_HAVE_MPRIS)
if(radiobird_have_mpris)
    radiobird_add_test(tst_player_mpris radiobird_platform)
endif()
