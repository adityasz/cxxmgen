// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen foo foo.h --replace-path %t/ "" --restrict -- -std=c++26 -x c++-header
// RUN: %cxxmgen bar bar.h --replace-path %t/ "" --restrict -- -std=c++26 -x c++-header
// RUN: FileCheck foo_expected.cppm < foo.cppm
// RUN: FileCheck bar_expected.cppm < bar.cppm
// RUN: %check_line_count foo_expected.cppm foo.cppm
// RUN: %check_line_count bar_expected.cppm bar.cppm
//
// RUN: %cc -std=c++26 %mod_flags --precompile foo.cppm
// RUN: %cc -std=c++26 %mod_flags --precompile bar.cppm
// RUN: %cc -std=c++26 %mod_flags main_header.cpp -o expected
// RUN: %cc -std=c++26 %mod_flags main_module.cpp -o actual
//
// RUN: %diff <(./expected) <(./actual)

//--- foo.h
#pragma once

namespace foo {
enum E { X };
enum { Y };
enum class E2 { X };
enum struct E3 { X };

namespace {
	enum E4 { Z, W };
}

} // namespace foo

namespace {
	enum E4 { Z, W };
}

enum E { X };
enum { Y };
enum class E2 { X };
enum struct E3 { X };
//--- bar.h
#pragma once

#include "foo.h"

namespace foo {
enum E;
enum class E2;
enum struct E3;
} // namespace foo

enum E;
enum class E2;
enum struct E3;
//--- foo_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module foo;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::E;
// CHECK-DAG: using ::Y;
// CHECK-DAG: using ::E2;
// CHECK-DAG: using ::E3;
// CHECK-NEXT: namespace foo {
// CHECK-DAG: using foo::E;
// CHECK-DAG: using foo::Y;
// CHECK-DAG: using foo::E2;
// CHECK-DAG: using foo::E3;
// CHECK-NEXT: }
// CHECK-NEXT: }
//--- bar_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "bar.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module bar;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-NEXT: }
//--- main_header.cpp
#include "foo.h"
#include "bar.h"
#include "main.inc"
//--- main_module.cpp
import foo;
import bar;
#include "main.inc"
//--- main.inc
import std;

int main()
{
	std::apply(
	    [](auto &&...x) { (std::println("{}", static_cast<int>(x)), ...); },
	    std::tuple{
	        X,
	        E::X,
	        Y,
	        E2::X,
	        E3::X,
	        foo::X,
	        foo::Y,
	        foo::E2::X,
	        foo::E3::X,
	    }
	);
}
