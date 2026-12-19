# The catalogue, library and import tests (included from tests/CMakeLists.txt).
radiobird_add_test(tst_catalogue_store radiobird_catalogue)
set_tests_properties(tst_catalogue_store PROPERTIES TIMEOUT 180)
radiobird_add_test(tst_catalogue_seed radiobird_catalogue)
target_compile_definitions(tst_catalogue_seed PRIVATE RADIOBIRD_SEED_PATH="${PROJECT_SOURCE_DIR}/data/stations.seed")
set_tests_properties(tst_catalogue_seed PROPERTIES TIMEOUT 180 SKIP_REGULAR_EXPRESSION "SKIP   : ")
radiobird_add_test(tst_library_store radiobird_library)
radiobird_add_test(tst_import_formats radiobird_library)
target_compile_definitions(tst_import_formats PRIVATE RADIOBIRD_TEST_DATA="${PROJECT_SOURCE_DIR}/tests/data")
radiobird_add_test(tst_catalogue_directory radiobird_catalogue)
set_tests_properties(tst_catalogue_directory PROPERTIES TIMEOUT 180)
# Talks to radio-browser.info only when RADIOBIRD_NETWORK_TESTS=1; skips otherwise.
radiobird_add_test(tst_catalogue_network radiobird_catalogue)
set_tests_properties(tst_catalogue_network PROPERTIES TIMEOUT 400 SKIP_REGULAR_EXPRESSION "SKIP   : ")
# The listener's data when things go wrong: damaged, newer, locked files, backups, imports,
# recordings left behind, upgrades from every schema version.
radiobird_add_test(tst_user_data radiobird_library radiobird_catalogue radiobird_player)
set_tests_properties(tst_user_data PROPERTIES TIMEOUT 120)
