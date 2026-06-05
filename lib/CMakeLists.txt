find_package(LLVM REQUIRED CONFIG)
find_package(Clang REQUIRED CONFIG)

cxxmgen_add_library(llvm_modules
    MODULES_DIR ${CMAKE_SOURCE_DIR}/modules/llvm
    MODULES ADT.cppm Support.cppm
    LINK_LIBS PUBLIC LLVM
)

cxxmgen_add_library(clang_modules
    MODULES_DIR ${CMAKE_SOURCE_DIR}/modules/clang
    MODULES AST.cppm Frontend.cppm Tooling.cppm
    LINK_LIBS PUBLIC clang-cpp
)

add_subdirectory(ModuleGenerator)
