// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen M a.h --namespace=foo --replace-path %t/ "" -o module.cppm -- -std=c++26 -x c++-header -I .
// RUN: FileCheck expected.cppm < module.cppm
// RUN: %check_line_count expected.cppm module.cppm

//--- a.h
#pragma once

class C {};

namespace bar {
class C {};
}

namespace foo {
class C {};

namespace bar {
class C {};
}
}
//--- expected.cppm
// CHECK: module;
// CHECK-EMPTY:
// CHECK-NEXT: #include "a.h"
// CHECK-EMPTY:
// CHECK-NEXT: export module M;
// CHECK-EMPTY:
// CHECK-NEXT: export {
// CHECK-NEXT: namespace foo {
// CHECK-NEXT: using foo::C;
// CHECK-NEXT: namespace bar {
// CHECK-NEXT: using foo::bar::C;
// CHECK-NEXT: }
// CHECK-NEXT: }
// CHECK-NEXT: }
