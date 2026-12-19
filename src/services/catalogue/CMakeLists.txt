# services/catalogue: the station list. A local SQLite copy with full-text search, filled from
# the list the app ships and refreshed from radio-browser.info, which is also asked live.
qt_add_library(radiobird_catalogue STATIC
    api_request.cpp
    api_request.h
    catalogue.cpp
    catalogue.h
    catalogue_reader.cpp
    catalogue_reader.h
    catalogue_schema.cpp
    catalogue_schema.h
    catalogue_worker.cpp
    catalogue_worker.h
    catalogue_writer.cpp
    catalogue_writer.h
    dedupe.cpp
    dedupe.h
    directory_client.cpp
    directory_client.h
    logging.cpp
    logging.h
    logo_fallback.cpp
    logo_fallback.h
    radio_browser_json.cpp
    radio_browser_json.h
    seed_file.cpp
    seed_file.h
    station.h
)
radiobird_set_warnings(radiobird_catalogue)
target_link_libraries(radiobird_catalogue PUBLIC radiobird_core radiobird_core_db Qt6::Network Qt6::Sql)

# The station list the app ships (data/stations.seed, made by scripts/fetch-stations.py; kept out
# of git for its size). Copied next to the program for dev runs and tests, installed with it.
set(RADIOBIRD_SEED "${PROJECT_SOURCE_DIR}/data/stations.seed")
if(EXISTS "${RADIOBIRD_SEED}")
    configure_file("${RADIOBIRD_SEED}" "${CMAKE_BINARY_DIR}/bin/stations.seed" COPYONLY)
    install(FILES "${RADIOBIRD_SEED}" DESTINATION "${CMAKE_INSTALL_DATADIR}/radiobird")
else()
    message(STATUS "No bundled station list: run scripts/fetch-stations.py to make data/stations.seed. "
                   "Without it the first start waits for the first refresh.")
endif()
