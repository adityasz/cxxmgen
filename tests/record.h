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

struct A {
	static int x;
	template <typename T> static T y;
};

struct A1 {
	void a();
	friend int f(A1) { return 1; }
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

namespace foo {

struct A5 {
public:
	template <int N>
	int foo();

	class A55;
};

class A5::A55 {
public:
	int foo();

	template <int N>
	int bar();
};

class A6 {
public:
	template <int N>
	int foo();
};

} // namespace foo

template <typename T>
struct B {
	consteval const char *foo() { return "b"; }
};

template <typename T>
class C {
public:
	consteval const char *foo() { return "c"; }
};

int operator+(A1 a1, A2 a2);
//--- bar.h
#pragma once

#include "foo.h"

inline int A::x;
template <typename T> T A::y;

inline void A1::a() {}
inline A2::A2() {}
inline A3::~A3() {}
inline A4::operator int() const { return 0; }

namespace foo {
template <int N> int A5::foo() { return N; }

inline int A5::A55::foo() { return 0; }

template <int N> int A5::A55::bar() { return N; }

template <int N> int A6::foo() { return N; }
} // namespace foo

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
//--- foo_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module foo;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::A;
// CHECK-DAG: using ::A1;
// CHECK-DAG: using ::A2;
// CHECK-DAG: using ::A3;
// CHECK-DAG: using ::A4;
// CHECK-DAG: using ::operator+;
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
// CHECK-NEXT: namespace foo {
// CHECK-DAG: using foo::A5;
// CHECK-DAG: using foo::A6;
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
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
// CHECK-DAG: using ::D;
// CHECK-DAG: using ::operator+;
// CHECK-NEXT: }
// CHECK-EMPTY:
// CHECK-DAG: using ::A;
// CHECK-DAG: using ::A1;
// CHECK-DAG: using ::A2;
// CHECK-DAG: using ::A3;
// CHECK-DAG: using ::A4;
// CHECK-DAG: using foo::A5;
// CHECK-DAG: using foo::A6;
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
	auto x = int(A4{}) + foo::A5{}.foo<3>();
	std::apply(
	    [](auto &&...s) { (std::println("{}", s), ...); },
	    std::tuple{
		    f(A1{}),
	        A1{} + A2{},
	        B<float>{}.foo(),
	        B<int>{}.foo(),
	        C<int>{}.foo(),
	        C<int *>{}.foo(),
			foo::A5::A55{}.foo(),
			foo::A5::A55{}.bar<3>(),
			foo::A6{}.foo<3>()
	    }
	);
}
