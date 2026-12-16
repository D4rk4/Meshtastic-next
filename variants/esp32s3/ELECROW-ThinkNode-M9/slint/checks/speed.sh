#!/bin/sh
set -eu
[ "$#" -eq 1 ] || { echo "Usage: sh checks/speed.sh /path/to/montenegro/gmapsupp.img" >&2; exit 1; }
case "$1" in /*) card="$1" ;; *) card="$PWD/$1" ;; esac
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -I stubs -DM9_SLINT \
    -x c++ speed.cpp.in ../Memory.cpp -o "$tmp/speed"
"$tmp/speed" "${M9_BASEMAP:-../../maps/world/gmapbmap.img}" "$card"
