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

extern "C" {
	int f();
	extern int x;
}

extern "C" int g();
//--- bar.h
#pragma once

#include "foo.h"

extern "C" {
	int h();
}
//--- foo_expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module foo;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::f;
// CHECK-DAG: using ::g;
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
// CHECK-DAG: using ::h;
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

int f() { return 1; }
int x = 2;
int g() { return 2; }
int h() { return 3; }

int main()
{
	std::println("{}", f());
	std::println("{}", x);
	std::println("{}", g());
	std::println("{}", h());
}
