cmake_minimum_required(VERSION 4.3)

project(cxxmgen
    VERSION 0.1.0
    LANGUAGES C CXX
)

set(CMAKE_CXX_MODULE_STD 1)
set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_SCAN_FOR_MODULES ON)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wpedantic -Wextra -march=native")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -fsanitize=address,leak,undefined")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

list(PREPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
include(AddCXXMGen)
include(cxxmgen)

option(BOOTSTRAP "" ON)

if(BOOTSTRAP)
    add_compile_definitions(BOOTSTRAP)
elseif(NOT DEFINED CXXMGEN_EXECUTABLE)
    set(CXXMGEN_EXECUTABLE "${CMAKE_BINARY_DIR}/tools/cxxmgen${CMAKE_EXECUTABLE_SUFFIX}")
endif()
if(DEFINED CXXMGEN_EXECUTABLE AND NOT EXISTS "${CXXMGEN_EXECUTABLE}")
    message(FATAL_ERROR "cxxmgen not found at ${CXXMGEN_EXECUTABLE}.")
endif()

find_package(LLVM REQUIRED CONFIG)
find_package(Clang REQUIRED CONFIG)

if(BOOTSTRAP)
	set(libs clang-cpp LLVM)
else()
    include(generate_modules)
	set(libs clang_modules llvm_modules)
endif()

add_subdirectory(lib)
add_subdirectory(tools)
add_subdirectory(tests)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CXXMGEN_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/cxxmgen")

configure_package_config_file(
    cmake/cxxmgenConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/cxxmgenConfig.cmake"
    INSTALL_DESTINATION "${CXXMGEN_INSTALL_CMAKEDIR}"
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/cxxmgenConfigVersion.cmake"
    COMPATIBILITY SameMajorVersion
)

install(
    EXPORT cxxmgenTargets
    FILE cxxmgenTargets.cmake
    NAMESPACE cxxmgen::
    DESTINATION "${CXXMGEN_INSTALL_CMAKEDIR}"
)

install(
    FILES
        cmake/cxxmgen.cmake
        "${CMAKE_CURRENT_BINARY_DIR}/cxxmgenConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/cxxmgenConfigVersion.cmake"
    DESTINATION "${CXXMGEN_INSTALL_CMAKEDIR}"
)
