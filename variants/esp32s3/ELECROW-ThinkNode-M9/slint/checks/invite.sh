#!/bin/sh
set -eu
cd "$(dirname "$0")"
bin="${TMPDIR:-/tmp}/m9-invite-test-$$"
trap 'rm -f "$bin"' EXIT
for test in invite.cpp.in invite-chaos.cpp.in invite-token.cpp.in; do
	${CXX:-c++} -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -x c++ "$test" -o "$bin"
	"$bin"
done
