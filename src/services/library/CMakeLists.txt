# services/library: what the user keeps (favourites, folders, own stations, histories), import and
# export, and the full backup.
qt_add_library(radiobox_library STATIC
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
radiobox_set_warnings(radiobox_library)
target_link_libraries(radiobox_library PUBLIC radiobox_core radiobox_core_db radiobox_catalogue Qt6::Sql)
