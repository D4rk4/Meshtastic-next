#!/bin/sh
set -eu
case "${1:-}" in
"") card="" ;;
/*) card="$1" ;;
*) card="$PWD/$1" ;;
esac
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for test in geo bridge packed roads fleet world updates damage pan map-chaos tools scope locks \
	radio-settings active-tools active-tools-ui theme identity translations legacy map-transfer; do
	"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I simulator -I stubs -DM9_SLINT \
		-fsanitize=address,undefined -x c++ "$test.cpp.in" ../Memory.cpp -o "$tmp/$test"
	case "$test" in
	pan | map-chaos | map-transfer) "$tmp/$test" ${card:+"$card"} ;;
	*) "$tmp/$test" ;;
	esac
	echo "$test passed"
done
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I active-tools-alloc -I simulator -I stubs -DM9_SLINT \
	-fsanitize=address,undefined -x c++ active-tools-memory.cpp.in -o "$tmp/active-tools-memory"
"$tmp/active-tools-memory"
python3 legacy-store.py
sh meshwork-pager.sh
sh meshwork-controller.sh
