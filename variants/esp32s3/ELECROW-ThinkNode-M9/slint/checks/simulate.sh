#!/bin/sh
set -eu
mapfile=${1:-}
case "$mapfile" in "" | /*) ;; *) mapfile="$PWD/$mapfile" ;; esac
cd "$(dirname "$0")/.."
deps="${M9_DEPS:-$PWD/../../../../.pio/libdeps/thinknode_m9-slint}"
if [ ! -f "$deps/Crypto/SHA256.cpp" ] || [ ! -f "$deps/LovyanGFX/src/lgfx/utility/lgfx_miniz.c" ]; then
	echo "Install the thinknode_m9-slint dependencies with pio pkg install first" >&2
	exit 1
fi
out="$PWD/target/simulator"
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$PWD/target}"
mkdir -p "$out"
set -- -I"$deps/Crypto" -I"$deps/LovyanGFX/src" -Ichecks/simulator -Ichecks/stubs -DM9_SLINT -DM9_MW31=1 -DM9_MW32=1 -DM9_SIM_TEST
if [ "${M9_BENCH:-0}" = 1 ]; then
	profile=release
	cargo build --locked --release --lib
	set -- "$@" -O2
else
	profile=debug
	cargo build --locked --lib
	set -- "$@" -fsanitize=address,undefined -fno-sanitize-recover=all
fi
"${CC:-cc}" "$@" -c "$deps/LovyanGFX/src/lgfx/utility/lgfx_miniz.c" -o "$out/miniz.o"
"${CC:-cc}" "$@" -c "$deps/LovyanGFX/src/lgfx/utility/lgfx_qrcode.c" -o "$out/qrcode.o"
set -- "$@" -x c++ checks/simulator.cpp.in -x none "$out/miniz.o" "$out/qrcode.o" \
	../MeshWork.cpp ../MeshWorkProtocol.cpp ../MeshWorkObjects.cpp ../MeshWorkDreCodec.cpp ../MeshWorkDreStore.cpp \
	"$deps/Crypto/Crypto.cpp" "$deps/Crypto/SHA256.cpp" "$deps/Crypto/Hash.cpp" \
	"$CARGO_TARGET_DIR/$profile/libm9_slint.a"
case "$(uname)" in
Darwin) set -- "$@" -framework CoreFoundation -framework AppKit -framework Security ;;
*) set -- "$@" -lpthread -ldl ;;
esac
"${CXX:-c++}" -std=c++20 "$@" -o "$out/m9"
if [ -n "${M9_FULL_STEPS:-}" ]; then
	exec "$out/m9" "$out/frames/full"
fi
M9_FULL_STEPS=192 "$out/m9" "$out/frames/full"
if [ -n "${M9_LIST_STEPS:-}" ]; then
	exec "$out/m9" "$out/frames/lists"
fi
M9_LIST_STEPS=128 "$out/m9" "$out/frames/lists"
M9_CHAT_TEST=1 "$out/m9" "$out/frames"
M9_INVITE_DEMO=send "$out/m9" "$out/frames/sender"
M9_INVITE_DEMO=receive "$out/m9" "$out/frames/receiver"
"$out/m9" "$out/frames" ${mapfile:+"$mapfile"}
