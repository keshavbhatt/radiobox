# core/db: SQLite connections, transactions and schema migrations for the stores of the services
# layer, and text folded the way search compares it. Depends on Qt only.
qt_add_library(radiobox_core_db STATIC
    checkpointer.cpp
    checkpointer.h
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
radiobox_set_warnings(radiobox_core_db)
target_include_directories(radiobox_core_db PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(radiobox_core_db PUBLIC Qt6::Core Qt6::Sql)
