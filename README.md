# cxxmgen

A tool to generate module interface units from header files.

Interesting declarations (see [tests](tests)) are exported. `using` declarations
are added for other declarations outside the `export-block` to prevent them from
being discarded (see *decl-reachable* [module.global.frag]).

## Usage

```console
cxxmgen <MODULE_NAME> <HEADER>... [-o <PATH>]
        [--angle-brackets]
        [--replace-path <FROM> <TO>]...
        [--restrict[=<PATH>]...]
        [--namespace=<nested-name-specifier>]
        [--internal-linkage-as-header=<PATH>]
        [-j <JOBS>]
        --
        [compiler command line]
```

You will usually have `-resource-dir $(clang -print-resource-dir)` in the
compiler command line. Also, clang treats `.h` files as C headers; use
`-x c++-header` to treat them as C++ headers.

- `-o <PATH>` specifies the path to generate the module interface unit.
- `--angle-brackets` controls whether `#include "/path/to/header"` is added
  to the global module fragment or `#include </path/to/header>`.
- `--replace-path <FROM> <TO>` can be used to replace the prefix `<FROM>`
  in the include paths with `<TO>`. For example,
  `--replace-path /usr/include/ ""`. This can be specified multiple times.
- `--restrict[=<PATH>]` can be used to filter declarations by path. If no path
  is provided, declarations not in the headers in the command-line are ignored.
  Otherwise, declarations not in the provided path(s) are ignored. This can be
  specified multiple times.
- `--namespace=<nested-name-specifier>` can be used to filter declarations by
  namespace.
- `--internal-linkage-as-header=<PATH>` can be used to generate a header file
  containing declarations with internal linkage, which cannot be exported by
  the module. For example, `constexpr int p = 2147483647;` has internal linkage
  (but `inline constexpr int p = ...` does not).
- `-j <JOBS>` can be used to use at most `JOBS` CPUs. Defaults to number of
  CPUs.

### Example

```console
$ cxxmgen clang.AST -o modules/clang/AST.cppm                                  \
    /usr/include/clang/AST/{ASTConsumer,ASTContext,Decl,RecursiveASTVisitor}.h \
    --restrict=/usr/include/clang/AST                                          \
    --replace-path /usr/include/ ""                                            \
    --angle-brackets                                                           \
    -- -x c++-header -resource-dir $(clang -print-resource-dir)
```

```cpp
module;

#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Decl.h>
#include <clang/AST/RecursiveASTVisitor.h>

export module clang.AST;

export {
using ::operator*;
// ...
```

[`cmake/cxxmgen.cmake`](cmake/cxxmgen.cmake) also provides a function to use
as part of the build system to generate modules from headers; see
[`cmake/generate_modules.cmake`](cmake/generate_modules.cmake) for example
usage. This uses `-j 1` by default to let the build system handle
parallelization; use `JOBS <JOBS>` to configure.
```cmake
find_package(cxxmgen)
cxxmgen(<MODULE-NAME>
    OUTPUT <PATH>
    HEADERS <PATH>...
    [IL_HEADER <PATH>]
    [REPLACE_PATHS <FROM>:<TO>...]
    [RESTRICT]
    [RESTRICT_PATHS <PATH>...]
    [NAMESPACE <NESTED-NAME-SPECIFIER>]
    [ANGLE_BRACKETS]
    [JOBS <JOBS>]
    [CLANG_OPTS <OPT>...]
)
```

## Installation

See the [CMake experimental features guide](https://github.com/Kitware/CMake/blob/master/Help/dev/experimental.rst)
(for the right CMake version) to get the value for the `import std` gate.

- Generate the build system:
  ```console
  $ cmake --preset release-build   \
      -DCMAKE_CXX_COMPILER=clang++ \
      -DCMAKE_EXPERIMENTAL_CXX_IMPORT_STD=<UUID>
  ```
- Compile: `cmake --build build/release -j [<jobs>]`
- Install: `cmake --install build/release [--prefix <prefix>]`

## Development

Compile commands when using modules are very different between compilers.
The tests contain commands for clang.

Incremental builds can be significantly sped up by generating modules from Clang
and LLVM headers:

```console
$ cmake --preset <PRESET>                      \
    -DCMAKE_CXX_COMPILER=clang++               \
    -DCMAKE_EXPERIMENTAL_CXX_IMPORT_STD=<UUID> \
    -DBOOTSTRAP=OFF                            \
    [-DCXXMGEN_EXECUTABLE=<PATH>]
```

If a pre-built binary is not available, build with `BOOTSTRAP=ON` (default) to
get the cxxmgen binary, and then turn it off.

## Acknowledgements

This project was forked from
[cxx-module-generator](https://github.com/RichardLuo0/cxx-module-generator).
