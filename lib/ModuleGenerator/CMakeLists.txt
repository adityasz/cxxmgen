cxxmgen_add_library(ModuleGenerator
    ModuleGenerator.cpp
    MODULES ModuleGenerator.cppm
    LINK_LIBS PUBLIC ${libs}
)
