pkg_check_modules(MOSQUITTO REQUIRED IMPORTED_TARGET libmosquitto)
find_package(CLI11 CONFIG REQUIRED)

add_library(sensor_sim_core STATIC src/sim.cpp)
target_include_directories(sensor_sim_core PUBLIC src)
target_link_libraries(sensor_sim_core PUBLIC foreshock_core)

add_executable(sensor-sim src/main.cpp)
target_link_libraries(sensor-sim PRIVATE sensor_sim_core PkgConfig::MOSQUITTO CLI11::CLI11)

if(FORESHOCK_TESTS)
    add_executable(sensor-sim-test tests/sim_test.cpp)
    target_link_libraries(sensor-sim-test PRIVATE sensor_sim_core GTest::gtest_main)
    add_test(NAME sensor-sim COMMAND sensor-sim-test)
endif()
