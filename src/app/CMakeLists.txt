# app: the program itself. Version metadata is generated from CMake, never hand-written.
configure_file(version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/app/version.h" @ONLY)

qt_add_executable(radiobird
    main.cpp
)
radiobird_set_warnings(radiobird)
target_include_directories(radiobird PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(radiobird PRIVATE radiobird_services)
set_target_properties(radiobird PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

install(TARGETS radiobird RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
