# services/library: what the user keeps (favourites, folders, own stations, histories), import and
# export, and the full backup.
qt_add_library(radiobird_library STATIC
    backup.cpp
    backup.h
    history.cpp
    history.h
    importer.cpp
    importer.h
    library.cpp
    library.h
    library_folders.cpp
    library_schema.cpp
    library_schema.h
    library_types.cpp
    library_types.h
    logging.cpp
    logging.h
    other_apps.cpp
    other_apps.h
    station_formats.h
    station_formats_read.cpp
    station_formats_write.cpp
)
radiobird_set_warnings(radiobird_library)
target_link_libraries(radiobird_library PUBLIC radiobird_core radiobird_core_db radiobird_catalogue Qt6::Sql)
