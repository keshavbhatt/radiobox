# platform: what the desktop offers the app, each behind a small class the app talks to: media
# controls (MPRIS on Linux), sleep and wake, the network coming back. Depends on core only.
# D-Bus parts are built only when Qt D-Bus is found; without it they stay quiet, and Windows
# gets its own backends here later.
find_package(Qt6 ${RADIOBIRD_QT_MIN_VERSION} QUIET COMPONENTS DBus)

qt_add_library(radiobird_platform STATIC
    autostart.cpp
    autostart.h
    media_controls.cpp
    media_controls.h
    notices.cpp
    notices.h
    platform_logging.cpp
    platform_logging.h
    wake_watcher.cpp
    wake_watcher.h
)
radiobird_set_warnings(radiobird_platform)
target_link_libraries(radiobird_platform PUBLIC radiobird_core Qt6::Network)

if(TARGET Qt6::DBus)
    target_sources(radiobird_platform PRIVATE
        autostart_portal.cpp
        autostart_portal.h
        mpris/mpris_adaptors.cpp
        mpris/mpris_adaptors.h
        mpris/mpris_service.cpp
        mpris/mpris_service.h
    )
    target_link_libraries(radiobird_platform PUBLIC Qt6::DBus)
    target_compile_definitions(radiobird_platform PUBLIC RADIOBIRD_HAVE_DBUS RADIOBIRD_HAVE_MPRIS)
    set_property(GLOBAL PROPERTY RADIOBIRD_HAVE_MPRIS ON)
    message(STATUS "Radiobird: MPRIS media controls with Qt D-Bus")
else()
    set_property(GLOBAL PROPERTY RADIOBIRD_HAVE_MPRIS OFF)
    message(STATUS "Radiobird: no Qt D-Bus, no MPRIS media controls")
endif()
