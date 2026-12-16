#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for test in geo bridge packed roads fleet world; do
    "${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I stubs -DM9_SLINT \
        -fsanitize=address,undefined -x c++ "$test.cpp.in" ../Memory.cpp -o "$tmp/$test"
    "$tmp/$test"
    echo "$test passed"
done
