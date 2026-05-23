find_package(GTest REQUIRED)

add_executable(CMGTest test_generator.cpp ${CMAKE_SOURCE_DIR}/src/generator.cpp)
target_compile_definitions(CMGTest PRIVATE "TESTCASE_DIR=\"${CMAKE_SOURCE_DIR}/tests/cases\"")
target_link_libraries(CMGTest
    PRIVATE
        GTest::gtest
        GTest::gtest_main
        clang-cpp
        LLVM
)

enable_testing()
add_test(NAME CMGTest COMMAND test_cmg)
