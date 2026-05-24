add_executable(cxxmgen CXXModuleGenerator.cpp)
target_link_libraries(cxxmgen PRIVATE ModuleGenerator clang-cpp LLVM)
