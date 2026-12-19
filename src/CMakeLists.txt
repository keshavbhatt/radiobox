# The app, layered: core -> services, platform -> ui -> app. Each layer is a static library (the app an
# executable), so the linker keeps the direction.
add_subdirectory(core)
add_subdirectory(services)
add_subdirectory(platform)
add_subdirectory(ui)
add_subdirectory(app)
