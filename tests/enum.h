// RUN: mkdir -p %t
// RUN: %cxxmgen %s --replace-path %S/ "" --name=M -o %t -- -std=c++26 -x c++-header -I%S
// RUN: diff -u %t/enum.cppm %S/Expected/enum.cppm

#pragma once

enum E { X, Y };

enum { Z, W };
