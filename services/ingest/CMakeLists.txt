find_package(nlohmann_json CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)

add_library(ingest_core STATIC src/message.cpp src/power.cpp src/store.cpp src/mqtt.cpp)
target_include_directories(ingest_core PUBLIC src)
target_link_libraries(ingest_core PUBLIC foreshock_core foreshock_pg nlohmann_json::nlohmann_json)

add_executable(foreshock-ingest src/main.cpp)
target_link_libraries(foreshock-ingest PRIVATE ingest_core CLI11::CLI11)

if(FORESHOCK_TESTS)
    add_executable(foreshock-ingest-test tests/message_test.cpp tests/power_test.cpp tests/mqtt_test.cpp)
    target_link_libraries(foreshock-ingest-test PRIVATE ingest_core GTest::gtest_main)
    add_test(NAME foreshock-ingest COMMAND foreshock-ingest-test)

    add_executable(foreshock-ingest-db-test tests/store_test.cpp)
    target_link_libraries(foreshock-ingest-db-test PRIVATE ingest_core GTest::gtest_main)
    add_test(NAME foreshock-ingest-db COMMAND foreshock-ingest-db-test)
    set_tests_properties(foreshock-ingest-db PROPERTIES LABELS db)
endif()
