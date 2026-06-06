// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen M dir/c.h --replace-path %t/ "" -o 1.cppm -- -std=c++26 -x c++-header -I .
// RUN: %cxxmgen M dir/c.h --restrict --replace-path %t/ "" -o 2.cppm -- -std=c++26 -x c++-header -I .
// RUN: %cxxmgen M dir/c.h --restrict=%t/dir --replace-path %t/ "" -o 3.cppm -- -std=c++26 -x c++-header -I .
// RUN: %cxxmgen M dir/c.h --restrict=%t/a.h --restrict=%t/dir --replace-path %t/ "" -o 4.cppm -- -std=c++26 -x c++-header -I .
// RUN: FileCheck expected_1.cppm < 1.cppm
// RUN: FileCheck expected_2.cppm < 2.cppm
// RUN: FileCheck expected_3.cppm < 3.cppm
// RUN: FileCheck expected_4.cppm < 4.cppm
// RUN: %check_line_count expected_1.cppm 1.cppm
// RUN: %check_line_count expected_2.cppm 2.cppm
// RUN: %check_line_count expected_3.cppm 3.cppm
// RUN: %check_line_count expected_4.cppm 4.cppm

//--- a.h
#pragma once
struct A {};
//--- dir/b.h
#pragma once
#include "a.h"
struct B {};
//--- dir/c.h
#pragma once
#include "b.h"
struct C {};
//--- expected_1.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "dir/c.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module M;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::A;
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
// CHECK-NEXT: }
//--- expected_2.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "dir/c.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module M;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-NEXT: using ::C;
// CHECK-NEXT: }
//--- expected_3.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "dir/c.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module M;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
// CHECK-NEXT: }
//--- expected_4.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "dir/c.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module M;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::A;
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
// CHECK-NEXT: }
