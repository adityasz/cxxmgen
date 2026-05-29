// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: cd %t
//
// RUN: %cxxmgen input.h --replace-path %t/ "" -- -std=c++26 -x c++-header
//
// RUN: %cc -std=c++26 %mod_flags --precompile input.cppm
// RUN: %cc -std=c++26 %mod_flags main_header.cpp -o expected
// RUN: %cc -std=c++26 %mod_flags main_module.cpp -o actual
//
// RUN: %diff <(./expected) <(./actual)

//--- input.h
#pragma once

namespace foo {
enum E { X };
enum { Y };
enum class E2 { X };
enum struct E3 { X };
} // namespace foo

enum E { X };
enum { Y };
enum class E2 { X };
enum struct E3 { X };

enum E;

//--- main_header.cpp
#include "input.h"
#include "main.inc"

//--- main_module.cpp
import input;
#include "main.inc"

//--- main.inc
import std;

int main()
{
	std::apply(
	    [](auto &&...x) { (std::println("{}", static_cast<int>(x)), ...); },
	    std::tuple{
	        X,
	        E::X,
	        Y,
	        E2::X,
	        E3::X,
	        foo::X,
	        foo::Y,
	        foo::E2::X,
	        foo::E3::X,
	    }
	);
}
