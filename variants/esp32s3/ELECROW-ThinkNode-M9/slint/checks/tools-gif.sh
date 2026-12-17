#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
out="$here/../target/simulator"
M9_RECORD_TOOLS=1 sh "$here/simulate.sh" "$@"
ffmpeg -y -loglevel error -framerate 5 -i "$out/frames/instrument-%03d.ppm" \
	-filter_complex 'scale=640:480:flags=neighbor,split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=none' \
	-loop 0 -final_delay 90 "$out/M9-Tools.gif"
