find_package(nlohmann_json CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)
pkg_check_modules(HTTPLIB REQUIRED IMPORTED_TARGET cpp-httplib)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)

add_library(api_core STATIC
    src/db.cpp
    src/files.cpp
    src/json.cpp
    src/notify.cpp
    src/routes.cpp
    src/status.cpp
    src/text.cpp)
target_include_directories(api_core PUBLIC src)
target_link_libraries(api_core PUBLIC foreshock_core foreshock_pg nlohmann_json::nlohmann_json
                      PkgConfig::HTTPLIB PkgConfig::CURL)

add_executable(foreshock-api src/main.cpp)
target_link_libraries(foreshock-api PRIVATE api_core CLI11::CLI11)

if(FORESHOCK_TESTS)
    add_executable(foreshock-api-test
        tests/db_test.cpp
        tests/files_test.cpp
        tests/notify_test.cpp
        tests/routes_test.cpp
        tests/status_test.cpp)
    target_link_libraries(foreshock-api-test PRIVATE api_core GTest::gtest_main)
    add_test(NAME foreshock-api COMMAND foreshock-api-test)

    add_executable(foreshock-api-db-test tests/store_test.cpp)
    target_link_libraries(foreshock-api-db-test PRIVATE api_core GTest::gtest_main)
    add_test(NAME foreshock-api-db COMMAND foreshock-api-db-test)
    set_tests_properties(foreshock-api-db PROPERTIES LABELS db)
endif()
