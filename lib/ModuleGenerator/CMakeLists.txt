cxxmgen_add_library(ModuleGenerator
    ModuleGenerator.cpp
    MODULES ModuleGenerator.cppm
    LINK_LIBS PUBLIC clang_modules llvm_modules
)
set_property(TARGET ModuleGenerator PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
