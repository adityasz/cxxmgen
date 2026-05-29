// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen input.h --replace-path %t/ "" --name=M -- -std=c++26 -x c++-header
// RUN: FileCheck expected.cppm < input.cppm

//--- other.h
#pragma once

class A {};

template <typename T>
class B {};

template <typename T>
class C {};

//--- input.h
#pragma once

#include "other.h"

class A;

template <>
class B<int> {};

template <typename T>
class C<T *> {};

class D {};

//--- expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "input.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module M;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-NEXT: using ::D;
// CHECK-NEXT: }
// CHECK-EMPTY:
// CHECK-DAG: using ::B;
// CHECK-DAG: using ::C;
