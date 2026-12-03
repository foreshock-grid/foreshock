pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(CJSON REQUIRED IMPORTED_TARGET libcjson)

add_library(fetch_energy_charts_core STATIC src/frequency.c)
target_include_directories(fetch_energy_charts_core PUBLIC src)
target_link_libraries(fetch_energy_charts_core PUBLIC PkgConfig::CJSON)

add_executable(fetch-energy-charts src/main.c)
target_link_libraries(fetch-energy-charts PRIVATE fetch_energy_charts_core PkgConfig::CURL)

if(FORESHOCK_TESTS)
    add_executable(fetch-energy-charts-test tests/frequency_test.c)
    target_link_libraries(fetch-energy-charts-test PRIVATE fetch_energy_charts_core)
    add_test(NAME fetch-energy-charts COMMAND fetch-energy-charts-test)
endif()
