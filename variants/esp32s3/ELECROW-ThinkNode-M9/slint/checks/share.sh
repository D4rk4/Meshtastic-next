#!/bin/sh
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(git -C "$here" rev-parse --show-toplevel)
deps="$root/.pio/libdeps/thinknode_m9-slint"
nanopb="$deps/Nanopb"
lgfx="$deps/LovyanGFX/src"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
flags="-fsanitize=address,undefined -fno-omit-frame-pointer"
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror $flags -x c++ "$here/share.cpp.in" -o "$tmp/share"
"$tmp/share"
for file in pb_common pb_encode pb_decode; do
	"${CC:-cc}" -std=c11 $flags -I"$nanopb" -c "$nanopb/$file.c" -o "$tmp/$file.o"
done
"${CC:-cc}" -std=c11 $flags -I"$lgfx" -c "$lgfx/lgfx/utility/lgfx_qrcode.c" -o "$tmp/qr.o"
set --
for source in "$root"/src/mesh/generated/meshtastic/*.pb.cpp; do
	case "${source##*/}" in deviceonly*.pb.cpp) continue ;; esac
	set -- "$@" "$source"
done
for mode in 0 1; do
	"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror $flags -DUSERPREFS_EVENT_MODE="$mode" \
		-I"$nanopb" -I"$lgfx" -I"$root/src/mesh/generated" -x c++ "$here/share-native.cpp.in" -x none \
		"$@" "$tmp"/*.o -o "$tmp/native-$mode"
	if [ "$mode" = 0 ] && [ "$(uname -s)" = Darwin ] && command -v swift >/dev/null 2>&1; then
		"$tmp/native-$mode" "$tmp/contact" "$tmp/channel"
		swift "$here/share-vision.swift" "$tmp/contact" "$tmp/channel"
	else
		"$tmp/native-$mode"
	fi
done
printf '%s\n' 'Share checks passed'
