# ui: the window, its places and their parts, on ktechpit-style. It shows what the model
# interfaces in model/ give it, so it builds and runs on the fake data before the services are
# joined to it, and does not link them.
qt_add_library(radiobox_ui STATIC
    model/fake_data.cpp
    model/fake_data.h
    model/fake_player_tools.cpp
    model/fake_options.cpp
    model/fake_options.h
    model/fake_player_tools.h
    model/options.h
    model/player_tools.h
    model/playing_state.h
    model/search.h
    model/sources.h
    model/station.cpp
    model/station.h
    pages/browse_page.cpp
    pages/browse_page.h
    pages/favourites_page.cpp
    pages/favourites_page.h
    pages/history_page.cpp
    pages/history_page.h
    pages/home_page.cpp
    pages/home_page.h
    pages/page.cpp
    pages/page.h
    pages/recordings_page.cpp
    pages/recordings_page.h
    pages/results_page.cpp
    pages/results_page.h
    player/alarm_sheet.cpp
    player/alarm_sheet.h
    player/cover_accent.cpp
    player/cover_accent.h
    player/equalizer_panel.cpp
    player/equalizer_panel.h
    player/full_visualizer.cpp
    player/full_visualizer.h
    player/now_backdrop.cpp
    player/now_backdrop.h
    player/now_playing_page.cpp
    player/now_playing_page.h
    player/player_parts.cpp
    player/player_parts.h
    player/player_screens.cpp
    player/player_screens.h
    player/player_text.cpp
    player/player_text.h
    player/sleep_menu.cpp
    player/sleep_menu.h
    player/small_player.cpp
    player/small_player.h
    player/visualizer_looks.cpp
    player/visualizer_looks.h
    player/visualizer_motion.cpp
    player/visualizer_motion.h
    player/visualizer_view.cpp
    player/visualizer_view.h
    look.cpp
    look.h
    parts/accent_swatches.cpp
    parts/accent_swatches.h
    parts/art_fade.cpp
    parts/art_fade.h
    parts/choice_box.cpp
    parts/choice_box.h
    parts/controls.cpp
    parts/controls.h
    parts/flow_row.cpp
    parts/flow_row.h
    parts/menus.cpp
    parts/menus.h
    parts/picture_button.cpp
    parts/picture_button.h
    parts/recycle_grid.cpp
    parts/recycle_grid.h
    parts/recycle_list.cpp
    parts/recycle_list.h
    parts/rows.cpp
    parts/rows.h
    parts/shelf.cpp
    parts/shelf.h
    parts/picture_hue.cpp
    parts/picture_hue.h
    parts/station_art.cpp
    parts/station_art.h
    parts/station_card.cpp
    parts/station_card.h
    parts/text_lines.cpp
    parts/text_lines.h
    sheets/settings_sheet.cpp
    sheets/settings_sheet.h
    sheets/station_sheet.cpp
    sheets/station_sheet.h
    sheets/transfer_sheets.cpp
    sheets/transfer_sheets.h
    shell/ground.cpp
    shell/ground.h
    shell/main_window.cpp
    shell/main_window.h
    shell/page_motion.cpp
    shell/page_motion.h
    shell/playing_bar.cpp
    shell/playing_bar.h
    shell/reading_order.cpp
    shell/reading_order.h
    shell/top_bar.cpp
    shell/top_bar.h
    settings/desk_pages.cpp
    settings/hidden_sheet.cpp
    settings/hidden_sheet.h
    settings/settings_pages.h
    settings/settings_parts.cpp
    settings/settings_parts.h
    settings/sound_pages.cpp
    settings/station_pages.cpp
    shell/desk.cpp
    shell/desk.h
    shell/info_sheets.cpp
    shell/info_sheets.h
    shell/shortcuts.cpp
    shell/shortcuts.h
    shell/tray.cpp
    shell/tray.h
    shell/welcome.cpp
    shell/welcome.h
)
radiobox_set_warnings(radiobox_ui)
target_include_directories(radiobox_ui PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(radiobox_ui PUBLIC Qt6::Widgets ktechpit::style ktechpit_apps)

# Lucide glyphs the module does not carry, from the mocks' icon set, under the module's own
# prefix so that every icon call finds them by name.
file(GLOB glyph_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/glyphs/*.svg")
foreach(file IN LISTS glyph_files)
    get_filename_component(glyph "${file}" NAME)
    set_source_files_properties("${file}" PROPERTIES QT_RESOURCE_ALIAS "${glyph}")
endforeach()
qt_add_resources(radiobox_ui "radiobox_glyphs" PREFIX "/tk/icons" FILES ${glyph_files})
