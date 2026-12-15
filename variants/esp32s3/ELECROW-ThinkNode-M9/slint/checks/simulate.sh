#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
deps="${M9_DEPS:-$PWD/../../../../.pio/libdeps/thinknode_m9-slint}"
LVGL_DIR="${LVGL_DIR:-$deps/lvgl}"
if [ ! -f "$deps/Crypto/SHA256.cpp" ] || [ ! -f "$LVGL_DIR/lvgl.h" ]; then
    echo "Install the thinknode_m9-slint dependencies with pio pkg install first" >&2
    exit 1
fi
out="$PWD/target/simulator"
export CARGO_TARGET_DIR="$PWD/target"
mkdir -p "$out"
cmake -S "$LVGL_DIR" -B "$out/lvgl" -DLV_CONF_SKIP=ON \
    -DCMAKE_C_FLAGS="-DLV_COLOR_FORMAT_DEFAULT=LV_COLOR_FORMAT_RGB565 -DLV_MEM_SIZE=524288"
cmake --build "$out/lvgl" --target lvgl --parallel 6
cargo build
set -- -I"$deps/Crypto" -I"$deps/LovyanGFX/src" -I"$LVGL_DIR" -Ichecks/simulator -Ichecks/stubs -DM9_FLIPCTL_FOCUS -DM9_SLINT \
    -fsanitize=address,undefined -fno-sanitize-recover=all -DLV_CONF_SKIP -DLV_COLOR_FORMAT_DEFAULT=LV_COLOR_FORMAT_RGB565 -DLV_MEM_SIZE=524288
"${CC:-cc}" "$@" -c ../FlipCtlFonts.c -o "$out/fonts.o"
"${CC:-cc}" "$@" -c "$deps/LovyanGFX/src/lgfx/utility/lgfx_miniz.c" -o "$out/miniz.o"
set -- "$@" -x c++ checks/simulator.cpp.in -x none "$out/fonts.o" "$out/miniz.o" \
    ../MeshWork.cpp ../MeshWorkProtocol.cpp ../MeshWorkObjects.cpp \
    "$deps/Crypto/Crypto.cpp" "$deps/Crypto/SHA256.cpp" "$deps/Crypto/Hash.cpp" \
    target/debug/libm9_slint.a "$out/lvgl/liblvgl.a" "$out/lvgl/lib/liblvgl_thorvg.a"
case "$(uname)" in
    Darwin) set -- "$@" -framework CoreFoundation -framework AppKit -framework Security ;;
    *) set -- "$@" -lpthread -ldl ;;
esac
"${CXX:-c++}" -std=c++20 "$@" -o "$out/m9"
"$out/m9" "$out/frames"
