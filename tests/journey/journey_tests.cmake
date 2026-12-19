# Journeys through the window as a person takes them (tests/journey). With
# RADIOBOX_JOURNEY_CATALOGUE naming a copy of the station list they run on it, else on the
# invented stations; RADIOBOX_JOURNEY_INPUT=keys drives them by the keyboard alone and
# RADIOBOX_JOURNEY_SHOTS keeps a picture of every step.
qt_add_executable(tst_journey
    journey/journey.cpp
    journey/journey.h
    journey/journey_app.cpp
    journey/journey_app.h
    journey/tst_journey.cpp
)
radiobox_set_warnings(tst_journey)
set_target_properties(tst_journey PROPERTIES CXX_CLANG_TIDY "")
target_link_libraries(tst_journey PRIVATE radiobox_adapters radiobox_player_testing ktechpit::style_testing Qt6::Test)
add_test(NAME tst_journey COMMAND tst_journey)
add_test(NAME tst_journey_keys COMMAND tst_journey)
set_tests_properties(tst_journey PROPERTIES ENVIRONMENT "${RADIOBOX_TEST_ENV};RADIOBOX_JOURNEY_DATA=demo"
                     LABELS "unit" TIMEOUT 240 SKIP_REGULAR_EXPRESSION "SKIP   : ")
set_tests_properties(tst_journey_keys PROPERTIES
                     ENVIRONMENT "${RADIOBOX_TEST_ENV};RADIOBOX_JOURNEY_DATA=demo;RADIOBOX_JOURNEY_INPUT=keys"
                     LABELS "unit" TIMEOUT 240 SKIP_REGULAR_EXPRESSION "SKIP   : ")
