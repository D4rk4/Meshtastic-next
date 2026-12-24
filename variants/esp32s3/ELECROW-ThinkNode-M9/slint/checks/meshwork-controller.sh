#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
variant="$root/variants/esp32s3/ELECROW-ThinkNode-M9"
base=${M9_BASE:-"$root/.pio/m9-opt/base"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
targets="current extended"
if [ -f "$base/MeshWork.cpp" ]; then
	targets="base current extended"
fi
for target in $targets; do
	case "$target" in
	base)
		include="$base"
		set -- -DM9_BASELINE
		;;
	extended)
		include="$variant"
		set -- -DM9_SIM_TEST -DM9_MW31=1
		;;
	current)
		include="$variant"
		set -- -DM9_SIM_TEST
		;;
	esac
	"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined \
		-fno-sanitize-recover=all -DM9_SLINT "$@" -I "$include" -I "$here/simulator" -I "$here/stubs" \
		-x c++ "$here/meshwork-controller.cpp.in" -o "$tmp/$target"
	"$tmp/$target" >"$tmp/$target.check"
done
if [ -f "$tmp/base.check" ]; then
	grep '^CHECK ' "$tmp/base.check" >"$tmp/base.expected"
	grep '^CHECK ' "$tmp/current.check" >"$tmp/current.expected"
	diff -u "$tmp/base.expected" "$tmp/current.expected"
else
	echo "Saved baseline unavailable; current controller checks passed"
fi
cat "$tmp/current.check" "$tmp/extended.check"
