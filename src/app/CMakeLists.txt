# app: the program itself. Version metadata is generated from CMake, never hand-written.
configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/app/version.h" @ONLY)

# The services behind the interface's model: a library of its own so the tests can use it.
qt_add_library(radiobird_adapters STATIC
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
radiobird_set_warnings(radiobird_adapters)
target_link_libraries(radiobird_adapters PUBLIC radiobird_ui radiobird_catalogue radiobird_library radiobird_player
                                                radiobird_platform radiobird_core)

qt_add_executable(radiobird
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
radiobird_set_warnings(radiobird)
target_include_directories(radiobird PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(radiobird PRIVATE radiobird_adapters radiobird_services radiobird_ui ktechpit::style_testing)
set_target_properties(radiobird PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
# What's new reads the changelog that ships with the program.
qt_add_resources(radiobird "changelog" PREFIX "/radiobird" BASE "${PROJECT_SOURCE_DIR}"
                 FILES "${PROJECT_SOURCE_DIR}/CHANGELOG.md")

install(TARGETS radiobird RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
