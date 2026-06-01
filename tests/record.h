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

struct A1 {
	void a();
};

struct A2 {
	A2();
};

struct A3 {
	~A3();
};

struct A4 {
	operator int() const;
};

template <typename T>
struct B {
	consteval const char *foo() { return "b"; }
};

template <typename T>
class C {
public:
	consteval const char *foo() { return "c"; }
};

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

int operator+(A1 a1, A2 a2);
//--- bar.h
#pragma once

#include "foo.h"

inline void A1::a() {}
inline A2::A2() {}
inline A3::~A3() {}
inline A4::operator int() const { return 0; }

// Even if `using ::operator+` is not added to the module purview, this
// definition is not discarded by clang 22.1. I do not know why, since
// this does not seem to be decl-reachable from any declaration in
// bar_expected.cppm once that using-declaration is removed.
inline int operator+(A1 a1, A2 a2) { return 0; }

template <>
struct B<int> {
	consteval const char *foo() { return "int"; }
};

template <typename T>
class C<T *> {
public:
	consteval const char *foo() { return "T *"; }
};

class D {};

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
// CHECK-DAG: using ::A1;
// CHECK-DAG: using ::A2;
// CHECK-DAG: using ::A3;
// CHECK-DAG: using ::A4;
// CHECK-DAG: using ::operator+;
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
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
// CHECK-NEXT: using ::D;
// CHECK-NEXT: }
// CHECK-EMPTY:
// CHECK-DAG: using ::A1;
// CHECK-DAG: using ::A2;
// CHECK-DAG: using ::A3;
// CHECK-DAG: using ::A4;
// CHECK-DAG: using ::operator+;
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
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
	A1{}.a();
	A2 a2{};
	A3 a3{};
	std::apply(
	    [](auto &&...s) { (std::println("{}", s), ...); },
	    std::tuple{
	        A1{} + A2{},
	        B<float>{}.foo(),
	        B<int>{}.foo(),
	        C<int>{}.foo(),
	        C<int *>{}.foo(),
	        Z{X{}}.value,
	        W{Y{}}.value
	    }
	);
}
