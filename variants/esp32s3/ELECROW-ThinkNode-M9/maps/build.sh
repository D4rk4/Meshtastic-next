#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
python3 "$here/podgorica.py" "$1" > podgorica.osm
java -Xmx1g -jar "$2" --style-file="$here/style" --mapname=63240001 --family-id=9221 \
    --description=Podgorica --code-page=1252 --lower-case --copyright-message="© OpenStreetMap contributors" \
    --gmapsupp podgorica.osm
