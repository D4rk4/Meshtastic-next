#!/bin/sh
# Usage: sh checks/esp-emu.sh [read-only FAT image with /Garmin/gmapsupp.img]
# Requires the M9 build toolchain and esp-emu. Never install this test image on a radio.
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(git -C "$here" rev-parse --show-toplevel)
m9=variants/esp32s3/ELECROW-ThinkNode-M9
out="$here/../target/esp-emu"
case "${1:-}" in
"") card="" ;;
/*) card="$1" ;;
*) card="$PWD/$1" ;;
esac
test -z "$card" || test -s "$card"
emu=${ESP_EMU:-esp-emu}
command -v "$emu" >/dev/null
case "$emu" in */*) emu=$(cd "$(dirname "$emu")" && pwd)/$(basename "$emu") ;; esac
mkdir -p "$out"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -x c++ "$here/esp-lcd.cpp.in" -o "$tmp/lcd"
cd "$root"
# Compile the board in isolation. Keep test entry points out of installable firmware.
git archive HEAD | tar xf - -C "$tmp"
tar --exclude='*/target' --exclude='*/.prismor' -cf "$tmp/variant.tar" "$m9"
tar xf "$tmp/variant.tar" -C "$tmp"
cd "$tmp"
grep -q '^void setup()$' src/main.cpp
sed '/^void setup()$/i\
extern void m9EmuTest();
    /^void setup()$/ { n; a\
    m9EmuTest();
}' src/main.cpp >src/main.cpp.tmp
mv src/main.cpp.tmp src/main.cpp
grep -q '^uint32_t ticks()$' "$m9/Native.cpp"
sed '/^uint32_t ticks()$/,/^}$/d' "$m9/Native.cpp" >"$m9/Native.cpp.tmp"
mv "$m9/Native.cpp.tmp" "$m9/Native.cpp"
{
	printf '#define M9_ESP_EMU 1\n#define M9_SIM_TEST 1\n#undef NDEBUG\n'
	cat "$m9/FlipCtl.cpp"
	printf '\n#include "slint/checks/simulator.cpp.in"\n'
} >"$m9/FlipCtl.cpp.tmp"
mv "$m9/FlipCtl.cpp.tmp" "$m9/FlipCtl.cpp"
{
	echo '#define M9_SIM_TEST 1'
	cat "$m9/MeshWork.cpp"
} >"$m9/MeshWork.cpp.tmp"
mv "$m9/MeshWork.cpp.tmp" "$m9/MeshWork.cpp"
if [ -d "$root/.pio/libdeps/thinknode_m9-slint" ]; then
	mkdir -p .pio/libdeps
	cp -R "$root/.pio/libdeps/thinknode_m9-slint" .pio/libdeps/
fi
pio run -e thinknode_m9-slint -j "${M9_JOBS:-6}"
cd .pio/build/thinknode_m9-slint
set -- firmware-*.factory.bin
test "$#" -eq 1
cp "$1" "$tmp/qa.bin"
set -- littlefs-*.bin
test "$#" -eq 1
offset=$(awk -F, '$1 ~ /^spiffs/ {gsub(/ /,"",$4); print $4}' "$tmp/default_16MB.csv")
test "$offset" = 0xc90000
dd if="$1" of="$tmp/qa.bin" bs=65536 seek=201 conv=notrunc
for mode in C S R W F L A; do
	if [ "$mode" = W ] && [ -z "$card" ]; then continue; fi
	set -- --chip esp32s3 --psram-size 8M --firmware "$tmp/qa.bin" --timeout 1200s --exit-on M9_QA_COMPLETE --inject-on "QA SELECT" --inject "$mode"
	if [ -n "$card" ]; then set -- "$@" --sd "$card,ro,cs=48"; fi
	log="$out/$mode.log"
	"$emu" "$@" </dev/null >"$log" 2>&1 || {
		tail -30 "$log"
		exit 1
	}
	grep -q '^M9_QA_COMPLETE' "$log"
	grep -q "^QA mode=$(printf '%d' "'$mode")" "$log"
	if grep -E 'QA INVALID|Guru Meditation|assert failed|panic|Stack overflow' "$log"; then exit 1; fi
	if [ -n "$card" ]; then grep -q '^QA sd=1' "$log"; fi
	if [ "$mode" = F ]; then
		grep -q '^Full replay: .*steps=768' "$log"
		"$tmp/lcd" "$out/full" ${M9_REFERENCE_FULL:+"$M9_REFERENCE_FULL"} <"$log"
	fi
	if [ "$mode" = L ]; then
		grep -q '^List replay: .*chaos=512' "$log"
		if [ -n "${M9_REFERENCE_LISTS:-}" ]; then
			"$tmp/lcd" "$out/lists" "$M9_REFERENCE_LISTS" <"$log"
		else
			"$tmp/lcd" "$out/lists" <"$log"
		fi
	fi
	if [ "$mode" = A ]; then
		grep -q '^Status fields: ' "$log"
		if [ -n "$card" ]; then grep -q '^QA DYNAMIC pass=1' "$log"; fi
		if [ -n "${M9_REFERENCE_FRAMES:-}" ]; then
			"$tmp/lcd" "$out/frames" "$M9_REFERENCE_FRAMES" <"$log"
		else
			"$tmp/lcd" "$out/frames" <"$log"
		fi
	fi
	grep -E '^QA (BENCH|DYNAMIC|final)|^Full replay:|^List replay:|^FlipCTL:|^Screen chaos:|^Status fields:|^Follow GPS:' "$log"
done
