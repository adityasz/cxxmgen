execute_process(
    COMMAND ${CMAKE_CXX_COMPILER} -print-resource-dir
    OUTPUT_VARIABLE CLANG_RESOURCE_DIR
    OUTPUT_STRIP_TRAILING_WHITESPACE
)

function(generate_module name path headers_dir)
    set(headers ${ARGN})
    list(TRANSFORM headers PREPEND "${headers_dir}/")
    separate_arguments(cxx_flags NATIVE_COMMAND ${CMAKE_CXX_FLAGS})
    if(NOT DEFINED CMAKE_BUILD_TYPE)
        message(FATAL_ERROR "CMAKE_BUILD_TYPE must be set")
    endif()
    string(TOUPPER "${CMAKE_BUILD_TYPE}" uppercase_CMAKE_BUILD_TYPE)
    separate_arguments(build_type_flags NATIVE_COMMAND "${CMAKE_CXX_FLAGS_${uppercase_CMAKE_BUILD_TYPE}}")
    list(APPEND cxx_flags ${build_type_flags})
    cxxmgen(${name}
        OUTPUT "${path}"
        HEADERS ${headers}
        ANGLE_BRACKETS
        RESTRICT_PATHS "${headers_dir}"
        CLANG_OPTS ${cxx_flags} -x c++-header -resource-dir ${CLANG_RESOURCE_DIR}
    )
endfunction()

set(GENERATED_MODULE_DIR "${CMAKE_BINARY_DIR}/modules")

generate_module(clang.AST
    "${GENERATED_MODULE_DIR}/clang/AST.cppm"
    "${CLANG_INCLUDE_DIRS}/clang/AST"
    ASTConsumer.h
    ASTContext.h
    Decl.h
    RecursiveASTVisitor.h
)

generate_module(clang.Basic
    "${GENERATED_MODULE_DIR}/clang/Basic.cppm"
    "${CLANG_INCLUDE_DIRS}/clang/Basic"
    Linkage.h
    SourceManager.h
)

generate_module(clang.Frontend
    "${GENERATED_MODULE_DIR}/clang/Frontend.cppm"
    "${CLANG_INCLUDE_DIRS}/clang/Frontend"
    CompilerInstance.h
    FrontendAction.h
)

generate_module(clang.Tooling
    "${GENERATED_MODULE_DIR}/clang/Tooling.cppm"
    "${CLANG_INCLUDE_DIRS}/clang/Tooling"
    CommonOptionsParser.h
    Tooling.h
)

generate_module(llvm.ADT
    "${GENERATED_MODULE_DIR}/llvm/ADT.cppm"
    "${LLVM_INCLUDE_DIRS}/llvm/ADT"
    DenseSet.h
    SmallString.h
    SmallVector.h
    StringRef.h
    StringSet.h
    StringMap.h
    Twine.h
)

generate_module(llvm.Support
    "${GENERATED_MODULE_DIR}/llvm/Support.cppm"
    "${LLVM_INCLUDE_DIRS}/llvm/Support"
    Casting.h
    CommandLine.h
    FileSystem.h
    Path.h
    Error.h
    ThreadPool.h
    raw_ostream.h
)

cxxmgen_add_library(llvm_modules
    MODULES_DIR ${GENERATED_MODULE_DIR}/llvm
    MODULES ADT.cppm Support.cppm
    LINK_LIBS PUBLIC LLVM
)

cxxmgen_add_library(clang_modules
    MODULES_DIR ${GENERATED_MODULE_DIR}/clang
    MODULES AST.cppm Basic.cppm Frontend.cppm Tooling.cppm
    LINK_LIBS PUBLIC clang-cpp
)
