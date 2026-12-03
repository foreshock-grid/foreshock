find_package(CLI11 CONFIG REQUIRED)

add_library(engine_core STATIC
    src/band_power.cpp
    src/evaluate.cpp
    src/follow.cpp
    src/num.cpp
    src/prony.cpp
    src/risk.cpp
    src/store.cpp
    src/time.cpp
    src/voltage.cpp
    src/window.cpp)
target_include_directories(engine_core PUBLIC src)
target_link_libraries(engine_core PUBLIC foreshock_core foreshock_pg)

add_executable(foreshock-engine src/main.cpp)
target_link_libraries(foreshock-engine PRIVATE engine_core CLI11::CLI11)

add_executable(foreshock-evaluate src/bin/evaluate.cpp)
target_link_libraries(foreshock-evaluate PRIVATE engine_core CLI11::CLI11)

if(FORESHOCK_TESTS)
    add_executable(foreshock-engine-test
        tests/band_power_test.cpp
        tests/evaluate_test.cpp
        tests/follow_test.cpp
        tests/prony_test.cpp
        tests/risk_test.cpp
        tests/time_test.cpp
        tests/voltage_test.cpp
        tests/window_test.cpp)
    target_link_libraries(foreshock-engine-test PRIVATE engine_core GTest::gtest_main)
    add_test(NAME foreshock-engine COMMAND foreshock-engine-test)

    add_executable(foreshock-engine-db-test tests/store_test.cpp)
    target_link_libraries(foreshock-engine-db-test PRIVATE engine_core GTest::gtest_main)
    add_test(NAME foreshock-engine-db COMMAND foreshock-engine-db-test)
    set_tests_properties(foreshock-engine-db PROPERTIES LABELS db)
endif()
