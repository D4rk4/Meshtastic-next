#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 - "$root/src/mesh/RadioInterface.cpp" "$tmp" <<'PY'
from pathlib import Path
import sys
source = Path(sys.argv[1]).read_text()
out = Path(sys.argv[2])
start = source.index('    power = loraConfig.tx_power;', source.index('void RadioInterface::applyModemConfig()'))
end = source.index('\n    uint32_t channel_num;', start)
(out / 'captured-power-apply.inc').write_text(source[start:end])
start = source.index('void RadioInterface::limitPower(')
end = source.index('\nvoid RadioInterface::deliverToReceiver(', start)
(out / 'captured-power-limit.inc').write_text(source[start:end])
PY
for target in m9 other; do
	for gain in 0 2; do
		if [ "$target" = m9 ]; then set -- -DM9_SLINT; else set --; fi
		"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined "$@" \
			-DTEST_GAIN="$gain" -I "$tmp" -x c++ "$here/profiles-power.cpp.in" -o "$tmp/test-$target-$gain"
		"$tmp/test-$target-$gain"
	done
done
