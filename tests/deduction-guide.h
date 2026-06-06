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

struct X {
	using value_type = int;
	int x() const { return 1; }
};

struct Y {
	int y() const { return 2; }
};

template <typename T>
struct Z {
	T value;

	template <typename U>
	Z(U u) : value(u.x()) {}
};

template <typename T>
struct W {
	T value;
	W(Y i) : value(i.y()) {}
};
//--- bar.h
#pragma once

#include "foo.h"

template <typename U>
Z(U) -> Z<typename U::value_type>;

W(Y) -> W<int>;
//--- foo_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module foo;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::X;
// CHECK-DAG: using ::Y;
// CHECK-DAG: using ::Z;
// CHECK-DAG: using ::W;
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
// CHECK-EMPTY:
// CHECK-DAG: using ::Z;
// CHECK-DAG: using ::W;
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
	    [](auto &&...s) { (std::println("{}", s), ...); },
	    std::tuple{Z{X{}}.value, W{Y{}}.value}
	);
}
