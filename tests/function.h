// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen foo.h --replace-path %t/ "" -- -std=c++26 -x c++-header
// RUN: %cxxmgen bar.h --replace-path %t/ "" -- -std=c++26 -x c++-header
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

template <int N>
int f() { return N; }

struct X {
	using value_type = int;
	int x() const { return 1; }
};

struct Y {
	int y() const { return 2; }
};

template <typename T>
struct A {
	T value;

	template <typename U>
	A(U u) : value(u.x()) {}
};

template <typename T>
struct B {
	T value;
	B(Y i) : value(i.y()) {}
};
//--- bar.h
#pragma once

#include "foo.h"

template <>
inline int f<0>() { return 1; }

template <int N>
int g() { return N; }

template <>
inline int g<0>() { return 1; }

template <typename U>
A(U) -> A<typename U::value_type>;

B(Y) -> B<int>;
//--- foo_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module foo;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::f;
// CHECK-DAG: using ::X;
// CHECK-DAG: using ::Y;
// CHECK-DAG: using ::A;
// CHECK-DAG: using ::B;
// CHECK-NEXT: }
//--- bar_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "bar.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module bar;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::g;
// CHECK-NEXT: }
// CHECK-EMPTY:
// CHECK-DAG: using ::f;
// CHECK-DAG: using ::A;
// CHECK-DAG: using ::B;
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

int main() {
	std::println("{}", f<0>());
	std::println("{}", f<1>());
	std::println("{}", g<0>());
	std::println("{}", g<1>());
	std::println("{}", A{X{}}.value);
	std::println("{}", B{Y{}}.value);
}
