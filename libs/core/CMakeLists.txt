add_library(foreshock_core STATIC src/number.cpp src/parse.cpp)
target_include_directories(foreshock_core PUBLIC include)

if(FORESHOCK_TESTS)
    add_executable(foreshock-core-test tests/number_test.cpp)
    target_link_libraries(foreshock-core-test PRIVATE foreshock_core GTest::gtest_main)
    add_test(NAME foreshock-core COMMAND foreshock-core-test)
endif()
