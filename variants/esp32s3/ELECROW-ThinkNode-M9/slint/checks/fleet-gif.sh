#!/bin/sh
set -eu
[ "$#" -eq 1 ] || { echo "Usage: sh checks/fleet-gif.sh /path/to/gmapsupp.img" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
sh "$here/simulate.sh" "$1"
out="$here/../target/simulator"
region=$(cat "$out/frames/region.txt")
case "$region" in Virpazar|Montenegro) prefix=virpazar ;; Podgorica) prefix=fleet ;; *) exit 1 ;; esac
# 180 one-second reports at 80 ms/frame. Use an exact palette and integer scaling.
for scale in 1 2; do
    ffmpeg -y -loglevel error -framerate 25/2 -i "$out/frames/$prefix-%03d.ppm" \
        -filter_complex "scale=iw*$scale:ih*$scale:flags=neighbor,split[a][b];[a]palettegen=stats_mode=full[p];[b][p]paletteuse=dither=none" \
        -frames:v 180 -loop 0 "$out/$region-Fleet-${scale}x.gif"
done
