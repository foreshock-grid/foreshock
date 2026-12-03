add_library(foreshock_core STATIC src/number.cpp src/parse.cpp)
target_include_directories(foreshock_core PUBLIC include)

pkg_check_modules(PQ REQUIRED IMPORTED_TARGET libpq)
add_library(foreshock_pg INTERFACE)
target_include_directories(foreshock_pg INTERFACE include)
target_link_libraries(foreshock_pg INTERFACE PkgConfig::PQ)

if(FORESHOCK_TESTS)
    add_executable(foreshock-core-test tests/number_test.cpp)
    target_link_libraries(foreshock-core-test PRIVATE foreshock_core GTest::gtest_main)
    add_test(NAME foreshock-core COMMAND foreshock-core-test)
endif()
