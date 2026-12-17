#!/bin/sh
set -eu
[ "$#" -eq 1 ] || {
	echo "Usage: sh checks/waypoint-gif.sh /path/to/gmapsupp.img" >&2
	exit 1
}
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
out="$here/../target/simulator"
sh "$here/simulate.sh" "$1"
M9_WAYPOINT_DEMO=1 "$out/m9" "$out/waypoints" "$1"
cd "$out/waypoints"
for name in map pan-east pan mark edit note ready options save saved list card info guide far forward channel broadcast peers direct queued notice-0 notice-1 notice-2 notice-3 notice-4 notice-5 notice-6 received open delete; do
	case "$name" in
	notice-*) count=1 ;;
	pan-east | mark | note | info | list | peers) count=4 ;;
	card | guide | broadcast | direct | open) count=9 ;;
	*) count=6 ;;
	esac
	while [ "$count" -gt 0 ]; do
		cat "wp-$name.ppm"
		count=$((count - 1))
	done
done | ffmpeg -y -loglevel error -framerate 5 -f image2pipe -vcodec ppm -i - \
	-filter_complex 'scale=640:480:flags=neighbor,split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=none' \
	-loop 0 -final_delay 100 "$out/M9-Waypoints.gif"
