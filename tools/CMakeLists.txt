add_executable(cxxmgen CXXModuleGenerator.cpp)
target_link_libraries(cxxmgen PRIVATE ModuleGenerator ${libs})

install(
    TARGETS cxxmgen
    EXPORT cxxmgenTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
