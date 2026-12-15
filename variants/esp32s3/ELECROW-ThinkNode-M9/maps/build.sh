#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
area=${3:-podgorica}
case "$area" in
    podgorica) tile=63240001; family=9221; title=Podgorica ;;
    virpazar) tile=63240002; family=9222; title=Virpazar ;;
    *) echo "Choose podgorica or virpazar" >&2; exit 1 ;;
esac
python3 "$here/extract.py" "$1" "$area" > "$area.osm"
java -Xmx1g -jar "$2" --style-file="$here/style" --mapname="$tile" --family-id="$family" \
    --description="$title" --code-page=1252 --lower-case --copyright-message="© OpenStreetMap contributors" \
    --gmapsupp "$area.osm"
