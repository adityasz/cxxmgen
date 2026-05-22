add_executable(cmg main.cpp generator.cpp)
target_link_libraries(cmg PRIVATE clang-cpp LLVM)
