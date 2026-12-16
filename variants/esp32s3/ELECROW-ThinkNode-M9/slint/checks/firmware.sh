#!/bin/sh
set -eu
cd "$(dirname "$0")/../../../../.."
dir=".pio/build/${1:-thinknode_m9-slint}"
if [ -n "${2:-}" ]; then
    set -- "$dir/firmware-$1-$2.elf"
else
    set -- "$dir"/firmware-*.elf
fi
[ "$#" -eq 1 ] && [ -s "$1" ] || { echo "Expected one firmware ELF under $dir" >&2; exit 1; }
map="${1%.elf}.map"
test -s "$map"
symbols=$(mktemp)
trap 'rm -f "$symbols"' EXIT
"${NM:-xtensa-esp-elf-nm}" -C "$1" > "$symbols"
grep -E ' T m9_(create|render)$' "$symbols"
grep -q ' T m9_render$' "$symbols"
if grep -Ei 'liblvgl|/lvgl/|meshtastic-device-ui| [a-z] lv_[a-z]' "$map" "$symbols"; then
    echo "Unexpected graphics dependency in firmware" >&2
    exit 1
fi
if grep -Ei 'lgfx_pngle|flipctl::tiles::|flipctl::TileMap::' "$symbols"; then
    echo "Unexpected raster map code in firmware" >&2
    exit 1
fi
echo "Standalone Slint link verified"
