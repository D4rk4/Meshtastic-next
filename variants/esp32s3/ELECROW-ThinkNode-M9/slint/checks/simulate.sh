#!/bin/sh
set -eu
mapfile=${1:-}
case "$mapfile" in ""|/*) ;; *) mapfile="$PWD/$mapfile" ;; esac
cd "$(dirname "$0")/.."
deps="${M9_DEPS:-$PWD/../../../../.pio/libdeps/thinknode_m9-slint}"
if [ ! -f "$deps/Crypto/SHA256.cpp" ] || [ ! -f "$deps/LovyanGFX/src/lgfx/utility/lgfx_miniz.c" ]; then
    echo "Install the thinknode_m9-slint dependencies with pio pkg install first" >&2
    exit 1
fi
out="$PWD/target/simulator"
export CARGO_TARGET_DIR="$PWD/target"
mkdir -p "$out"
cargo build
set -- -I"$deps/Crypto" -I"$deps/LovyanGFX/src" -Ichecks/simulator -Ichecks/stubs -DM9_SLINT \
    -fsanitize=address,undefined -fno-sanitize-recover=all
"${CC:-cc}" "$@" -c "$deps/LovyanGFX/src/lgfx/utility/lgfx_miniz.c" -o "$out/miniz.o"
set -- "$@" -x c++ checks/simulator.cpp.in -x none "$out/miniz.o" \
    ../MeshWork.cpp ../MeshWorkProtocol.cpp ../MeshWorkObjects.cpp \
    "$deps/Crypto/Crypto.cpp" "$deps/Crypto/SHA256.cpp" "$deps/Crypto/Hash.cpp" \
    target/debug/libm9_slint.a
case "$(uname)" in
    Darwin) set -- "$@" -framework CoreFoundation -framework AppKit -framework Security ;;
    *) set -- "$@" -lpthread -ldl ;;
esac
"${CXX:-c++}" -std=c++20 "$@" -o "$out/m9"
"$out/m9" "$out/frames" ${mapfile:+"$mapfile"}
