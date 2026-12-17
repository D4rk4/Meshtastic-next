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
for unit in pb_common pb_decode pb_encode; do
	"${CC:-cc}" -std=c11 -O1 -g -fsanitize=address,undefined -I "$nanopb" \
		-c "$nanopb/$unit.c" -o "$tmp/$unit.o"
done
case "$(uname -s)" in
Darwin) strip=-Wl,-dead_strip ;;
*) strip=-Wl,--gc-sections ;;
esac
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined \
	-ffunction-sections -fdata-sections "$strip" -I "$nanopb" -I "$root/src/mesh/generated" \
	-x c++ "$here/active-tools-packet.cpp.in" -x none \
	"$root/src/mesh/generated/meshtastic/mesh.pb.cpp" "$root/src/mesh/generated/meshtastic/telemetry.pb.cpp" \
	"$tmp/pb_common.o" "$tmp/pb_decode.o" "$tmp/pb_encode.o" -o "$tmp/test"
"$tmp/test"
