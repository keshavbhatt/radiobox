find_package(Qt6 ${RADIOBIRD_QT_MIN_VERSION} REQUIRED COMPONENTS Test)

# Every test runs headless, with the app's own logging quiet; a dev build against the snap SDK
# runs it on the kf6-core24 runtime snap's libraries.
set(RADIOBIRD_TEST_ENV
    "QT_QPA_PLATFORM=offscreen"
    "QT_LOGGING_RULES=radiobird.*.debug=false"
    "QT_FORCE_STDERR_LOGGING=1"
)
if(RADIOBIRD_SNAP_RUNTIME)
    list(APPEND RADIOBIRD_TEST_ENV
        "LD_LIBRARY_PATH=${RADIOBIRD_SNAP_RUNTIME_LIB_PATH}"
        "QT_PLUGIN_PATH=${RADIOBIRD_SNAP_RUNTIME}/usr/lib/x86_64-linux-gnu/qt6/plugins")
endif()
if(RADIOBIRD_TEST_LIBMPV)
    list(APPEND RADIOBIRD_TEST_ENV "RADIOBIRD_LIBMPV=${RADIOBIRD_TEST_LIBMPV}")
endif()

# radiobird_add_test(<name> <library>...): tests/<name>.cpp linked to the given libraries.
function(radiobird_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    radiobird_set_warnings(${name})
    # Qt Test's slots and macros trip the readability checks; the tests are held to the warnings.
    set_target_properties(${name} PROPERTIES CXX_CLANG_TIDY "")
    target_link_libraries(${name} PRIVATE ${ARGN} Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "${RADIOBIRD_TEST_ENV}" LABELS "unit" TIMEOUT 60)
endfunction()

radiobird_add_test(tst_settings radiobird_core)
radiobird_add_test(tst_smoke radiobird_services)
radiobird_add_test(tst_mpv_library radiobird_services)
set_tests_properties(tst_mpv_library PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP   : ")

radiobird_add_test(tst_changelog Qt6::Core)
target_compile_definitions(tst_changelog PRIVATE
    RADIOBIRD_VERSION="${PROJECT_VERSION}"
    RADIOBIRD_CHANGELOG_PATH="${PROJECT_SOURCE_DIR}/CHANGELOG.md"
    RADIOBIRD_README_PATH="${PROJECT_SOURCE_DIR}/README.md"
    RADIOBIRD_METAINFO_PATH="${PROJECT_SOURCE_DIR}/dist/linux/com.ktechpit.radiobird.metainfo.xml"
    RADIOBIRD_DESKTOP_PATH="${PROJECT_SOURCE_DIR}/dist/linux/com.ktechpit.radiobird.desktop"
)

radiobird_add_test(tst_ui_smoke radiobird_ui ktechpit::style_testing)
radiobird_add_test(tst_ui_text radiobird_ui ktechpit::style_testing)
radiobird_add_test(tst_ui_adapters radiobird_adapters)
radiobird_add_test(tst_ui_search radiobird_ui ktechpit::style_testing)
radiobird_add_test(tst_ui_favourites radiobird_ui ktechpit::style_testing)
radiobird_add_test(tst_ui_library radiobird_adapters)
radiobird_add_test(tst_ui_history radiobird_ui ktechpit::style_testing)
radiobird_add_test(tst_ui_lists radiobird_adapters)
radiobird_add_test(tst_ui_lists_library radiobird_adapters)
set_tests_properties(tst_ui_lists_library PROPERTIES TIMEOUT 300)
radiobird_add_test(tst_ui_logos radiobird_adapters)
radiobird_add_test(tst_choice_lists radiobird_adapters)
radiobird_add_test(tst_ui_choice_box radiobird_ui)
radiobird_add_test(tst_ui_player radiobird_adapters ktechpit::style_testing)
radiobird_add_test(tst_ui_settings radiobird_adapters ktechpit::style_testing)
radiobird_add_test(tst_ui_shell radiobird_adapters ktechpit::style_testing)
radiobird_add_test(tst_desktop radiobird_adapters)
target_sources(tst_desktop PRIVATE "${PROJECT_SOURCE_DIR}/src/app/quit_signals.cpp")
radiobird_add_test(tst_ui_contrast radiobird_ui)

# The design system's guards over the window's code: spacing and margins from tokens, and no
# colour or size of its own.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME ui_lint COMMAND Python3::Interpreter
        "${PROJECT_SOURCE_DIR}/libs/ktechpit-style/scripts/ui_lint.py" "${PROJECT_SOURCE_DIR}/src/ui")
    add_test(NAME ui_literals COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/ui_literals.py" "${PROJECT_SOURCE_DIR}/src/ui")
    set_tests_properties(ui_lint ui_literals PROPERTIES LABELS "unit")
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/player_tests.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/catalogue_library_tests.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/journey/journey_tests.cmake")
