#!/usr/bin/env sh
a=$(wc -l < "$1")
b=$(wc -l < "$2")
[ "$a" = "$b" ] || { echo "$a != $b" >&2; exit 1; }
