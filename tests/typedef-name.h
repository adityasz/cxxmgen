// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen foo foo.h --replace-path %t/ "" --restrict -- -std=c++26 -x c++-header
// RUN: %cxxmgen bar bar.h --replace-path %t/ "" --restrict -- -std=c++26 -x c++-header
//
// RUN: FileCheck bar_expected.cppm < bar.cppm
// RUN: FileCheck foo_expected.cppm < foo.cppm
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

namespace A {}
namespace B = A;

class C {};
typedef C C1;

using C2 = C;

typedef struct {} D;
//--- bar.h
#pragma once

#include "foo.h"

namespace X {

class D {};

namespace X1 {

typedef D C1;
using C2 = C;

} // namespace X1

namespace X2 = X1;

} // namespace X

namespace Y = X;
//--- foo_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module foo;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG:  using ::C;
// CHECK-DAG:  using ::C1;
// CHECK-DAG:  using ::C2;
// CHECK-DAG:  using ::D;
// CHECK-DAG:  namespace B = A;
// CHECK-NEXT: }
//--- bar_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "bar.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module bar;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-NEXT: namespace Y = X;
// CHECK-NEXT: namespace X {
// CHECK-DAG:  namespace X2 = X::X1;
// CHECK-DAG:  using X::D;
// CHECK-NEXT: namespace X1 {
// CHECK-DAG:  using X::X1::C1;
// CHECK-DAG:  using X::X1::C2;
// CHECK-NEXT: }
// CHECK-NEXT: }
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
	    [](auto &&...name) { (std::println("{}", name), ...); },
	    std::tuple{
	        typeid(C1{}).name(),
	        typeid(C2{}).name(),
			typeid(D{}).name(),
	        typeid(Y::X2::C1{}).name(),
	        typeid(Y::X2::C2{}).name()
	    }
	);
}
