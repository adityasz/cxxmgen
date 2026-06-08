add_executable(cxxmgen CXXModuleGenerator.cpp)
set_property(TARGET cxxmgen PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
target_link_libraries(cxxmgen PRIVATE ModuleGenerator clang-cpp LLVM)
