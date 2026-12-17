#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
out="$here/../target/simulator"
if [ "${1:-}" != --frames ]; then
	sh "$here/simulate.sh" "$@"
fi
cd "$out/frames"
pair() {
	for frame in 00 01 02 03 04 05 06 07 08 09 10 11 12 13 14 15 16 17 18 19 20 21; do
		case "$frame" in
		00 | 01 | 02 | 21) count=6 ;;
		16 | 18) count=3 ;;
		*) count=1 ;;
		esac
		while [ "$count" -gt 0 ]; do
			cat "sender/invite-$frame.ppm" "receiver/invite-$frame.ppm"
			count=$((count - 1))
		done
	done
}
pair | ffmpeg -y -loglevel error -framerate 10 -f image2pipe -vcodec ppm -i - \
	-filter_complex 'tile=2x1:padding=5:color=0x181510,scale=iw*2:ih*2:flags=neighbor,split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=none' \
	-loop 0 -final_delay 135 "$out/M9-Channel-Invite.gif"
