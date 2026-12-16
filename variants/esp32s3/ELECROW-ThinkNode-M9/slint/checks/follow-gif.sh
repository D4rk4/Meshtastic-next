#!/bin/sh
set -eu
[ "$#" -eq 1 ] || { echo "Usage: sh checks/follow-gif.sh /path/to/gmapsupp.img" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd)
out="$here/../target/simulator"
sh "$here/simulate.sh" "$1"
case "$(cat "$out/frames/region.txt")" in
    Virpazar|Montenegro) ;;
    *) echo "Expected the Virpazar or Montenegro IMG" >&2; exit 1 ;;
esac
# Slow down only the start, the pan and C key presses, and the arrival.
for scale in 1 2; do
    ffmpeg -y -loglevel error -framerate 50/3 -i "$out/frames/follow-%03d.ppm" \
        -filter_complex "scale=iw*$scale:ih*$scale:flags=neighbor,setpts='PTS+12*gte(N,1)+18*gte(N,109)+18*gte(N,135)',split[a][b];[a]palettegen[p];[b][p]paletteuse=dither=none" \
        -fps_mode vfr -frames:v 300 -loop 0 -final_delay 140 "$out/Virpazar-Zeta-${scale}x.gif"
done
