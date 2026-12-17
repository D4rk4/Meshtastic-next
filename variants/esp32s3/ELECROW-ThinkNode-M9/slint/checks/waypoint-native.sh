#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
deps="$root/.pio/libdeps/thinknode_m9-slint/Nanopb"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for source in pb_common pb_encode pb_decode; do
	${CC:-cc} -std=c11 -DPB_VALIDATE_UTF8=1 -fsanitize=address,undefined -I"$deps" -c "$deps/$source.c" -o "$tmp/$source.o"
done
${CXX:-c++} -std=c++20 -DPB_VALIDATE_UTF8=1 -Wall -Wextra -Werror -fsanitize=address,undefined -I"$deps" -I"$root/src/mesh/generated" -x c++ "$here/waypoint-native.cpp.in" -x none "$tmp"/*.o -o "$tmp/test"
"$tmp/test"
${CXX:-c++} -std=c++20 -Wall -Wextra -Werror -x c++ "$here/waypoint-disabled.cpp.in" -o "$tmp/disabled"
"$tmp/disabled"
