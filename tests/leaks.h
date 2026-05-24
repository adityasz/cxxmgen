// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: %cxxmgen %t/input.h --replace-path %t/ "" --name=M -o %t -- -std=c++26 -x c++-header -I%t
// RUN: diff -u %t/input.cppm %S/Expected/leaks.cppm

//--- other.h
#pragma once

class C {
	int x;
};

//--- input.h
#pragma once

#include "other.h"

class C;

class D {
	int x;
};
