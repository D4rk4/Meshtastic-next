#!/bin/sh
set -eu
root=$(CDPATH='' cd -- "$(dirname "$0")/../../../../.." && pwd)
variant="$root/variants/esp32s3/ELECROW-ThinkNode-M9"
deps=${M9_DEPS:-"$root/.pio/libdeps/thinknode_m9-slint"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
crypto="$deps/Crypto"
gfx="$deps/LovyanGFX/src"
set -- -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
"${CC:-cc}" "$@" -c "$gfx/lgfx/utility/lgfx_miniz.c" -o "$tmp/miniz.o"
set -- "$@" -std=c++20 -DM9_SLINT -I"$variant" -I"$crypto" -I"$gfx"
for source in Crypto Hash SHA256; do
	"${CXX:-c++}" "$@" -c "$crypto/$source.cpp" -o "$tmp/$source.o"
done
checks="$variant/slint/checks"
for extended in 0 1; do
	"${CXX:-c++}" "$@" -Wall -Wextra -Werror -DM9_MW31="$extended" "$variant/MeshWorkObjects.cpp" \
		"$variant/MeshWorkProtocol.cpp" "$root/bin/meshwork/objects.cpp" "$tmp"/*.o -o "$tmp/objects"
	"$tmp/objects"
	"${CXX:-c++}" "$@" -Wall -Wextra -Werror -DM9_MW31="$extended" -DM9_SIM_TEST -I"$checks/simulator" -I"$checks/stubs" \
		"$variant/MeshWorkObjects.cpp" "$variant/MeshWorkProtocol.cpp" -x c++ "$checks/meshwork-reliability.cpp.in" \
		-x none "$tmp"/*.o -o "$tmp/reliability"
	"$tmp/reliability"
done
"${CXX:-c++}" "$@" -Wall -Wextra -Werror -DM9_MW31=1 -DM9_MW32=1 -DM9_SIM_TEST -I"$checks/simulator" -I"$checks/stubs" \
	"$variant/MeshWorkObjects.cpp" "$variant/MeshWorkProtocol.cpp" "$variant/MeshWorkDreCodec.cpp" \
	"$variant/MeshWorkDreStore.cpp" -x c++ "$checks/meshwork-reliability.cpp.in" -x none "$tmp"/*.o -o "$tmp/reliability-dre"
"$tmp/reliability-dre"
