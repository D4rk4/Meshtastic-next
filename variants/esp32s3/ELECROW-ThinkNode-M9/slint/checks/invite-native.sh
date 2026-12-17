#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
deps="$root/.pio/libdeps/thinknode_m9-slint"
tmp=$(mktemp -d)
bin="$tmp/native"
trap 'rm -rf "$tmp"' EXIT
for source in pb_common pb_encode pb_decode; do
	${CC:-cc} -std=c11 -fsanitize=address,undefined -I"$deps/Nanopb" -c "$deps/Nanopb/$source.c" -o "$tmp/$source.o"
done
${CXX:-c++} -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -I"$deps/Nanopb" -I"$deps/Crypto" -I"$root/src/mesh/generated" -x c++ "$here/invite-native.cpp.in" "$deps/Crypto/Crypto.cpp" "$deps/Crypto/SHA256.cpp" "$deps/Crypto/Hash.cpp" "$root/src/mesh/generated/meshtastic/channel.pb.cpp" -x none "$tmp"/*.o -o "$bin"
"$bin"
${CXX:-c++} -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -I"$deps/Nanopb" -I"$root/src" -I"$root/src/mesh/generated" -x c++ "$here/invite-privacy.cpp.in" -o "$bin"
"$bin"
