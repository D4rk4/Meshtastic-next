#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../../.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 - "$root/src/modules/PositionModule.cpp" "$tmp/captured.inc" <<'PY'
from pathlib import Path
import sys
source = Path(sys.argv[1]).read_text()
start = source.index('int32_t PositionModule::runOnce()')
end = source.index('void PositionModule::sendLostAndFoundText()', start)
start2 = source.index('static inline void computeImpreciseLatLon', end)
end2 = source.index('\n#endif', source.index('void PositionModule::handleNewPosition()', start2))
Path(sys.argv[2]).write_text(source[start:end] + source[start2:end2])
PY
for event in 0 1; do
	"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -DM9_SLINT \
		-DUSERPREFS_EVENT_MODE="$event" -I "$tmp" -x c++ "$here/profiles-smart.cpp.in" -o "$tmp/test-$event"
	"$tmp/test-$event"
done
