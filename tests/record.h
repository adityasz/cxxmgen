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

class A {};

template <typename T>
struct B {
	consteval const char *foo() { return "b"; }
};

template <typename T>
class C {
public:
	consteval const char *foo() { return "c"; }
};
//--- bar.h
#pragma once

#include "foo.h"

class A;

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
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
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
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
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
	    std::tuple{B<float>{}.foo(), B<int>{}.foo(), C<int>{}.foo(), C<int *>{}.foo()}
	);
}
