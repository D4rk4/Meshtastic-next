#!/bin/sh
set -eu
root=$(CDPATH='' cd -- "$(dirname "$0")/../../../../.." && pwd)
card=${1:-"$root/.pio/m9-montenegro-z15/gmapsupp.img"}
case "$card" in /*) ;; *) card="$PWD/$card" ;; esac
cd "$(dirname "$0")"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/m9-map-dynamic.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I simulator -I stubs -DM9_SLINT \
	-fsanitize=address,undefined -x c++ map-dynamic.cpp.in ../Memory.cpp -o "$tmp/map-dynamic"
"$tmp/map-dynamic" "$card"
