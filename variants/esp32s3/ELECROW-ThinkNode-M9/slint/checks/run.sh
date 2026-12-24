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
for test in waypoint-guide ui-profile chat-scenarios navigation navigation-markers standalone geo bridge packed roads fleet world updates damage pan map-chaos tools scope locks \
	parity connection profile-ui mqtt-profile mqtt-native radio-settings active-tools active-tools-ui theme identity translations legacy map-transfer; do
	"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I simulator -I stubs -DM9_SLINT \
		-fsanitize=address,undefined -x c++ "$test.cpp.in" ../Memory.cpp -o "$tmp/$test"
	case "$test" in
	pan | map-chaos | map-transfer) "$tmp/$test" ${card:+"$card"} ;;
	*) "$tmp/$test" ;;
	esac
	echo "$test passed"
done
root=$(CDPATH='' cd -- ../../../../.. && pwd)
nanopb=${M9_NANOPB:-"$root/.pio/libdeps/thinknode_m9-slint/Nanopb"}
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I "$root/src" -I "$root/src/mesh/generated" -I "$nanopb" \
	-fsanitize=address,undefined -x c++ wifi-native.cpp.in -o "$tmp/wifi-native"
"$tmp/wifi-native"
echo "Wi-Fi native settings passed"
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I active-tools-alloc -I simulator -I stubs -DM9_SLINT \
	-fsanitize=address,undefined -x c++ active-tools-memory.cpp.in -o "$tmp/active-tools-memory"
"$tmp/active-tools-memory"
for variant in USERPREFS_EVENT_MODE MESHTASTIC_EXCLUDE_MQTT; do
	"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -I simulator -I stubs -DM9_SLINT -D"$variant"=1 \
		-fsanitize=address,undefined -x c++ mqtt-native.cpp.in ../Memory.cpp -o "$tmp/mqtt-$variant"
	"$tmp/mqtt-$variant"
done
python3 legacy-store.py
python3 history-store.py
sh profiles.sh
sh profiles-power.sh
sh share.sh
sh invite.sh
sh invite-native.sh
sh waypoint-native.sh
sh waypoint-store.sh
if [ -n "$card" ]; then sh map-dynamic.sh "$card"; fi
sh packet.sh
sh meshwork-pager.sh
sh meshwork-controller.sh
sh meshwork-wire.sh
