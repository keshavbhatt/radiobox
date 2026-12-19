# player: playing, recording and the sound, on libmpv. libmpv is loaded while the app runs, so
# nothing links to it; its client and render headers are vendored in libs/mpv/include.
qt_add_library(radiobird_player STATIC
    alarm_clock.cpp
    alarm_clock.h
    equalizer.cpp
    equalizer.h
    mpv_handle.cpp
    mpv_handle.h
    mpv_library.cpp
    mpv_library.h
    player.cpp
    player.h
    player_logging.cpp
    player_logging.h
    player_settings.cpp
    player_settings.h
    playlist.cpp
    playlist.h
    recorder.cpp
    recorder.h
    recording_file.cpp
    recording_file.h
    recordings_index.cpp
    recordings_index.h
    sleep_timer.cpp
    sleep_timer.h
    song_artwork.cpp
    song_artwork.h
    song_title.cpp
    song_title.h
    sound_chain.cpp
    sound_chain.h
    station.h
    visualizer.cpp
    visualizer.h
)
radiobird_set_warnings(radiobird_player)
target_include_directories(radiobird_player SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/libs/mpv/include")
target_link_libraries(radiobird_player PUBLIC radiobird_core Qt6::Network)
