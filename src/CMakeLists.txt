add_executable(cmg main.cpp)
target_link_libraries(cmg PRIVATE clang-cpp LLVM)
