find_package(Qt6 ${RADIOBOX_QT_MIN_VERSION} REQUIRED COMPONENTS Test)

# Every test runs headless, with the app's own logging quiet; a dev build against the snap SDK
# runs it on the kf6-core24 runtime snap's libraries. The region is fixed, India in English as
# the tests were written: numbers are grouped ("1,284 stations") and Browse starts from India,
# on a machine set to another region or to none (a CI runner) too.
set(RADIOBOX_TEST_ENV
    "LANG=en_IN"
    "LC_ALL=en_IN"
    "QT_QPA_PLATFORM=offscreen"
    "QT_LOGGING_RULES=radiobox.*.debug=false"
    "QT_FORCE_STDERR_LOGGING=1"
)
if(RADIOBOX_SNAP_RUNTIME)
    list(APPEND RADIOBOX_TEST_ENV
        "LD_LIBRARY_PATH=${RADIOBOX_SNAP_RUNTIME_LIB_PATH}"
        "QT_PLUGIN_PATH=${RADIOBOX_SNAP_RUNTIME}/usr/lib/x86_64-linux-gnu/qt6/plugins")
endif()
if(RADIOBOX_TEST_LIBMPV)
    list(APPEND RADIOBOX_TEST_ENV "RADIOBOX_LIBMPV=${RADIOBOX_TEST_LIBMPV}")
endif()

# radiobox_add_test(<name> <library>...): tests/<name>.cpp linked to the given libraries.
function(radiobox_add_test name)
    qt_add_executable(${name} ${name}.cpp)
    radiobox_set_warnings(${name})
    # Qt Test's slots and macros trip the readability checks; the tests are held to the warnings.
    set_target_properties(${name} PROPERTIES CXX_CLANG_TIDY "")
    target_link_libraries(${name} PRIVATE ${ARGN} Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "${RADIOBOX_TEST_ENV}" LABELS "unit" TIMEOUT 60)
endfunction()

radiobox_add_test(tst_settings radiobox_core)
radiobox_add_test(tst_smoke radiobox_services)
radiobox_add_test(tst_mpv_library radiobox_services)
set_tests_properties(tst_mpv_library PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP   : ")

radiobox_add_test(tst_changelog Qt6::Core)
target_compile_definitions(tst_changelog PRIVATE
    RADIOBOX_VERSION="${PROJECT_VERSION}"
    RADIOBOX_CHANGELOG_PATH="${PROJECT_SOURCE_DIR}/CHANGELOG.md"
    RADIOBOX_README_PATH="${PROJECT_SOURCE_DIR}/README.md"
    RADIOBOX_METAINFO_PATH="${PROJECT_SOURCE_DIR}/dist/linux/com.ktechpit.radiobox.metainfo.xml"
    RADIOBOX_DESKTOP_PATH="${PROJECT_SOURCE_DIR}/dist/linux/com.ktechpit.radiobox.desktop"
)

radiobox_add_test(tst_ui_smoke radiobox_ui ktechpit::style_testing)
radiobox_add_test(tst_ui_text radiobox_ui ktechpit::style_testing)
radiobox_add_test(tst_ui_adapters radiobox_adapters)
radiobox_add_test(tst_ui_search radiobox_ui ktechpit::style_testing)
radiobox_add_test(tst_ui_favourites radiobox_ui ktechpit::style_testing)
radiobox_add_test(tst_ui_library radiobox_adapters)
radiobox_add_test(tst_ui_history radiobox_ui ktechpit::style_testing)
radiobox_add_test(tst_ui_lists radiobox_adapters)
radiobox_add_test(tst_ui_lists_library radiobox_adapters)
set_tests_properties(tst_ui_lists_library PROPERTIES TIMEOUT 300)
radiobox_add_test(tst_ui_logos radiobox_adapters)
radiobox_add_test(tst_choice_lists radiobox_adapters)
radiobox_add_test(tst_ui_choice_box radiobox_ui)
radiobox_add_test(tst_ui_player radiobox_adapters ktechpit::style_testing)
radiobox_add_test(tst_ui_settings radiobox_adapters ktechpit::style_testing)
radiobox_add_test(tst_ui_shell radiobox_adapters ktechpit::style_testing)
radiobox_add_test(tst_desktop radiobox_adapters)
target_sources(tst_desktop PRIVATE "${PROJECT_SOURCE_DIR}/src/app/quit_signals.cpp")
radiobox_add_test(tst_ui_contrast radiobox_ui)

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
