find_program(LIT_TOOL NAMES lit REQUIRED)

set(CMG_BINARY_DIR "${CMAKE_BINARY_DIR}/tools")
set(DIFF_COMMAND "diff -u --color=always" CACHE STRING "Diff command used in tests")

# Only clang is supported
execute_process(
    COMMAND ${CMAKE_CXX_COMPILER} -stdlib=libc++ -print-library-module-manifest-path
    OUTPUT_VARIABLE LIBCXX_MODULES_PATH
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
set(STD_CPPM_PATH "")
file(READ "${LIBCXX_MODULES_PATH}" LIBCXX_MODULES)
string(JSON MODULES_LENGTH LENGTH "${LIBCXX_MODULES}" modules)
math(EXPR LOOP_MAX "${MODULES_LENGTH} - 1")
foreach(INDEX RANGE ${LOOP_MAX})
    string(JSON LOGICAL_NAME GET "${LIBCXX_MODULES}" modules ${INDEX} "logical-name")
    if(LOGICAL_NAME STREQUAL "std")
        string(JSON SOURCE_PATH GET "${LIBCXX_MODULES}" modules ${INDEX} "source-path")
        break()
    endif()
endforeach()

get_filename_component(LIBCXX_MODULES_DIR "${LIBCXX_MODULES_PATH}" DIRECTORY)
get_filename_component(STD_CPPM_PATH "${LIBCXX_MODULES_DIR}/${SOURCE_PATH}" ABSOLUTE)
set(STD_PCM_PATH "${CMAKE_CURRENT_BINARY_DIR}/std.pcm")
add_custom_command(
    OUTPUT "${STD_PCM_PATH}"
    COMMAND "${CMAKE_CXX_COMPILER}" -std=c++26 -stdlib=libc++ --precompile ${STD_CPPM_PATH} -o ${STD_PCM_PATH}
    DEPENDS "${STD_CPPM_PATH}"
    COMMENT "Compiling std"
)

configure_file(lit.cfg.py.in lit.cfg.py @ONLY)

add_custom_target(test-cxxmgen
    COMMAND ${LIT_TOOL} ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS cxxmgen ${STD_PCM_PATH}
    USES_TERMINAL
    COMMENT "Running tests"
)
