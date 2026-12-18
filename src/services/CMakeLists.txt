# services: what the app does, without a window: the catalogue and the player come here. Depends
# on core. The player library (libmpv) is loaded while the app runs, so nothing links to it; its
# client headers are vendored in libs/mpv/include.
qt_add_library(radiobird_services STATIC
    logging.cpp
    logging.h
    player/mpv_library.cpp
    player/mpv_library.h
    services.cpp
    services.h
)
radiobird_set_warnings(radiobird_services)
target_include_directories(radiobird_services SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/libs/mpv/include")
target_link_libraries(radiobird_services PUBLIC radiobird_core)
