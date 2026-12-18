# player: playing, recording and the sound, on libmpv. libmpv is loaded while the app runs, so
# nothing links to it; its client and render headers are vendored in libs/mpv/include.
qt_add_library(radiobird_player STATIC
    mpv_library.cpp
    mpv_library.h
    player_logging.cpp
    player_logging.h
)
radiobird_set_warnings(radiobird_player)
target_include_directories(radiobird_player SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/libs/mpv/include")
target_link_libraries(radiobird_player PUBLIC radiobird_core Qt6::Network)
