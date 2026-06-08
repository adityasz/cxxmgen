// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen foo foo.h --replace-path %t/ "" --restrict --internal-linkage-as-header foo_internal.h -- -std=c++26 -x c++-header
// RUN: %cxxmgen bar bar.h --replace-path %t/ "" --restrict -- -std=c++26 -x c++-header
// RUN: FileCheck foo_expected.cppm < foo.cppm
// RUN: FileCheck bar_expected.cppm < bar.cppm
// RUN: FileCheck foo_internal_expected.h < foo_internal.h
// RUN: %check_line_count foo_expected.cppm foo.cppm
// RUN: %check_line_count bar_expected.cppm bar.cppm
// RUN: %check_line_count foo_internal_expected.h foo_internal.h
//
// RUN: %cc -std=c++26 %mod_flags --precompile foo.cppm
// RUN: %cc -std=c++26 %mod_flags --precompile bar.cppm
// RUN: %cc -std=c++26 %mod_flags main_header.cpp -o expected
// RUN: %cc -std=c++26 %mod_flags main_module.cpp -o actual
//
// RUN: %diff <(./expected) <(./actual)

//--- foo.h
#pragma once

inline int a = 1;
extern int b;
extern const int c;
extern int &d;
extern int e[];
inline thread_local int f = 2;
inline constexpr int g = 3;
inline constinit int h = 4;
constexpr int i = 5;
static int j = 6;
static thread_local int k = 7;

template <typename T>
inline T x = T(3.141);
//--- bar.h
#pragma once

#include "foo.h"

template <>
inline int x<int> = 5;

template <typename T>
inline T *x<T *> = &a;
//--- foo_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module foo;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::a;
// CHECK-DAG: using ::b;
// CHECK-DAG: using ::c;
// CHECK-DAG: using ::d;
// CHECK-DAG: using ::e;
// CHECK-DAG: using ::f;
// CHECK-DAG: using ::g;
// CHECK-DAG: using ::h;
// CHECK-DAG: using ::x;
// CHECK-NEXT: }
//--- bar_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "bar.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module bar;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-NEXT: using ::x;
// CHECK-NEXT: }
//--- foo_internal_expected.h
// CHECK-DAG: constexpr int i = 5;
// CHECK-DAG: static int j = 6;
// CHECK-DAG: static thread_local int k = 7;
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

int b = 20;
extern const int c = 20;
int d_val = 30;
int &d = d_val;
int e[5] = {1, 2, 3, 4, 5};

template <>
double x<double> = 5.5;

int main()
{
	std::apply(
	    [](auto &&...x) { (std::println("{}", x), ...); },
	    std::tuple{
	        a, b, c, d, e[2], f, g, h, x<float>, x<long long>, x<int>, *x<int *>, x<double>
	    }
	);
}
