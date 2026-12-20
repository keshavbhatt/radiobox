# app: the program itself. Version metadata is generated from CMake, never hand-written.
configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/app/version.h" @ONLY)

# The services behind the interface's model: a library of its own so the tests can use it.
qt_add_library(radiobox_adapters STATIC
    adapters/address_checker.cpp
    adapters/address_checker.h
    adapters/catalogue_adapter.cpp
    adapters/catalogue_adapter.h
    adapters/choice_lists.cpp
    adapters/choice_lists.h
    command_line.cpp
    command_line.h
    adapters/convert.cpp
    adapters/convert.h
    adapters/library_adapter.cpp
    adapters/library_adapter.h
    adapters/logo_fetcher.cpp
    adapters/logo_fetcher.h
    adapters/options_adapter.cpp
    adapters/options_adapter.h
    adapters/media_link.cpp
    adapters/media_link.h
    adapters/player_adapter.cpp
    adapters/player_adapter.h
    adapters/player_tools_adapter.cpp
    adapters/player_tools_adapter.h
    adapters/recordings_adapter.cpp
    adapters/recordings_adapter.h
    adapters/real_data.cpp
    adapters/real_data.h
)
radiobox_set_warnings(radiobox_adapters)
target_link_libraries(radiobox_adapters PUBLIC radiobox_ui radiobox_catalogue radiobox_library radiobox_player
                                                radiobox_platform radiobox_core)

qt_add_executable(radiobox
    debug_hooks.cpp
    debug_hooks.h
    main.cpp
    perf_debug.cpp
    perf_debug.h
    player_debug.cpp
    player_debug.h
    quit_signals.cpp
    quit_signals.h
    shell_debug.cpp
    shell_debug.h
    start_watch.cpp
    start_watch.h
    window_start.cpp
    window_start.h
)
radiobox_set_warnings(radiobox)
target_include_directories(radiobox PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(radiobox PRIVATE radiobox_adapters radiobox_services radiobox_ui ktechpit::style_testing)
set_target_properties(radiobox PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What's new reads the changelog that ships with the program.
qt_add_resources(radiobox "changelog" PREFIX "/radiobox" BASE "${PROJECT_SOURCE_DIR}"
                 FILES "${PROJECT_SOURCE_DIR}/CHANGELOG.md")
# The app's icon inside the program, for the window and About when no icon theme has it (a run
# from the build, or a desktop that does not read the installed one for a Wayland window).
qt_add_resources(radiobox "app_icon" PREFIX "/radiobox" BASE "${PROJECT_SOURCE_DIR}/dist/linux/icons/hicolor/scalable/apps"
                 FILES "${PROJECT_SOURCE_DIR}/dist/linux/icons/hicolor/scalable/apps/com.ktechpit.radiobox.svg")

install(TARGETS radiobox RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
