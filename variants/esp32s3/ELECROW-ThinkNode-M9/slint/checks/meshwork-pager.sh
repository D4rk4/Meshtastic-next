#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
variant="$root/variants/esp32s3/ELECROW-ThinkNode-M9"
base=${M9_BASE:-"$root/.pio/m9-opt/base"}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -I "$variant" \
	-x c++ "$here/meshwork-pager.cpp.in" -o "$tmp/current"
"$tmp/current" >"$tmp/current.check"
if [ -f "$base/FlipCtlPaint.h" ]; then
	"${CXX:-c++}" -std=c++20 -O2 -Wall -Wextra -Werror -I "$base" -DM9_BASELINE \
		-x c++ "$here/meshwork-pager.cpp.in" -o "$tmp/base"
	"$tmp/base" >"$tmp/base.check"
	diff -u "$tmp/base.check" "$tmp/current.check"
	echo "Pager output matches saved baseline"
	"$tmp/base" --bench
else
	echo "Saved baseline unavailable; historical wrapping checks passed"
fi
"$tmp/current" --bench
"${CXX:-c++}" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
	-fno-sanitize-recover=all -I "$variant" -x c++ "$here/meshwork-pager.cpp.in" -o "$tmp/sanitized"
"$tmp/sanitized" >"$tmp/sanitized.check"
diff -u "$tmp/current.check" "$tmp/sanitized.check"
