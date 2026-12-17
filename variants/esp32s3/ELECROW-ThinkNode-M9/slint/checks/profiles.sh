#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
nanopb=${M9_NANOPB:-"$root/.pio/libdeps/thinknode_m9-slint/Nanopb"}
if [ ! -f "$nanopb/pb.h" ]; then
	echo "Nanopb not found at $nanopb; set M9_NANOPB to its source directory" >&2
	exit 1
fi
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined \
	-x c++ "$here/profiles.cpp.in" -o "$tmp/profile"
"$tmp/profile"
for event in 0 1; do
	"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-DUSERPREFS_EVENT_MODE="$event" -I "$nanopb" -I "$root/src/mesh/generated" \
		-x c++ "$here/profiles-native.cpp.in" -o "$tmp/native-$event"
	"$tmp/native-$event"
done
sh "$here/profiles-smart.sh"
