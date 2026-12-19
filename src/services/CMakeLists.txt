# services: what the app does, without a window: the catalogue and the player come here. Depends
# on core. The player library (libmpv) is loaded while the app runs, so nothing links to it; its
# client headers are vendored in libs/mpv/include.
add_subdirectory(player)
add_subdirectory(catalogue)
add_subdirectory(library)
qt_add_library(radiobird_services STATIC
    logging.cpp
    logging.h
    services.cpp
    services.h
)
radiobird_set_warnings(radiobird_services)
target_link_libraries(radiobird_services PUBLIC radiobird_core radiobird_player)
