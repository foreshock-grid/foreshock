pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)

add_library(fetch_energy_charts_core STATIC src/frequency.cpp)
target_include_directories(fetch_energy_charts_core PUBLIC src)
target_link_libraries(fetch_energy_charts_core PUBLIC foreshock_core nlohmann_json::nlohmann_json)

add_executable(fetch-energy-charts src/main.cpp)
target_link_libraries(fetch-energy-charts PRIVATE fetch_energy_charts_core PkgConfig::CURL CLI11::CLI11)

if(FORESHOCK_TESTS)
    add_executable(fetch-energy-charts-test tests/frequency_test.cpp)
    target_link_libraries(fetch-energy-charts-test PRIVATE fetch_energy_charts_core GTest::gtest_main)
    add_test(NAME fetch-energy-charts COMMAND fetch-energy-charts-test)
endif()
