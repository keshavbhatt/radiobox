# The catalogue, library and import tests (included from tests/CMakeLists.txt).
radiobird_add_test(tst_catalogue_store radiobird_catalogue)
set_tests_properties(tst_catalogue_store PROPERTIES TIMEOUT 180)
radiobird_add_test(tst_catalogue_seed radiobird_catalogue)
target_compile_definitions(tst_catalogue_seed PRIVATE RADIOBIRD_SEED_PATH="${PROJECT_SOURCE_DIR}/data/stations.seed")
set_tests_properties(tst_catalogue_seed PROPERTIES TIMEOUT 180 SKIP_REGULAR_EXPRESSION "SKIP   : ")
