# The catalogue, library and import tests (included from tests/CMakeLists.txt).
radiobox_add_test(tst_catalogue_store radiobox_catalogue)
set_tests_properties(tst_catalogue_store PROPERTIES TIMEOUT 180)
radiobox_add_test(tst_catalogue_seed radiobox_catalogue)
target_compile_definitions(tst_catalogue_seed PRIVATE RADIOBOX_SEED_PATH="${PROJECT_SOURCE_DIR}/data/stations.seed")
set_tests_properties(tst_catalogue_seed PROPERTIES TIMEOUT 180 SKIP_REGULAR_EXPRESSION "SKIP   : ")
radiobox_add_test(tst_library_store radiobox_library)
radiobox_add_test(tst_import_formats radiobox_library)
target_compile_definitions(tst_import_formats PRIVATE RADIOBOX_TEST_DATA="${PROJECT_SOURCE_DIR}/tests/data")
radiobox_add_test(tst_catalogue_directory radiobox_catalogue)
set_tests_properties(tst_catalogue_directory PROPERTIES TIMEOUT 180)
# Talks to radio-browser.info only when RADIOBOX_NETWORK_TESTS=1; skips otherwise.
radiobox_add_test(tst_catalogue_network radiobox_catalogue)
set_tests_properties(tst_catalogue_network PROPERTIES TIMEOUT 400 SKIP_REGULAR_EXPRESSION "SKIP   : ")
# The listener's data when things go wrong: damaged, newer, locked files, backups, imports,
# recordings left behind, upgrades from every schema version.
radiobox_add_test(tst_user_data radiobox_library radiobox_catalogue radiobox_player)
set_tests_properties(tst_user_data PROPERTIES TIMEOUT 120)
