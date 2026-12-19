# core: settings, paths, profiles, logging categories, the single-instance channel. Depends on Qt
# only.
qt_add_library(radiobox_core STATIC
    app_paths.cpp
    app_paths.h
    logging.cpp
    logging.h
    profile.cpp
    profile.h
    settings/settings.cpp
    settings/settings_desk.cpp
    settings/settings.h
    settings/settings_keys.h
    single_instance.cpp
    single_instance.h
)
radiobox_set_warnings(radiobox_core)
target_include_directories(radiobox_core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(radiobox_core PUBLIC Qt6::Core Qt6::Network)

add_subdirectory(db)
