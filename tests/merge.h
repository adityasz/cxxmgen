// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen M foo.h bar.h --replace-path %t/ "" -o module.cppm --restrict -- -std=c++26 -x c++-header
// RUN: FileCheck expected.cppm < module.cppm
// RUN: %check_line_count expected.cppm module.cppm

//--- foo.h
#pragma once

template <typename T>
class Foo {};
//--- bar.h
#pragma once

#include "foo.h"

class Bar {};

template <>
class Foo<int> {};
//--- expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "foo.h"
// CHECK-NEXT: #include "bar.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module M;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-DAG: using ::Foo;
// CHECK-DAG: using ::Bar;
// CHECK-NEXT: }
