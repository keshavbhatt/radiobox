# core/db: SQLite connections, transactions and schema migrations for the stores of the services
# layer, and text folded the way search compares it. Depends on Qt only.
qt_add_library(radiobird_core_db STATIC
    connection.cpp
    connection.h
    gui_guard.cpp
    gui_guard.h
    logging.cpp
    logging.h
    search_text.cpp
    search_text.h
    trouble.cpp
    trouble.h
)
radiobird_set_warnings(radiobird_core_db)
target_include_directories(radiobird_core_db PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(radiobird_core_db PUBLIC Qt6::Core Qt6::Sql)
