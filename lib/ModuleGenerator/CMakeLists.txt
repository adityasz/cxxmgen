add_library(ModuleGenerator OBJECT)
target_sources(ModuleGenerator PRIVATE ModuleGenerator.cpp)
target_link_libraries(ModuleGenerator PRIVATE clang-cpp LLVM)
