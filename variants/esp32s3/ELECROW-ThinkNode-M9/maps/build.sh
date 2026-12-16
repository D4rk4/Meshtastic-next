#!/bin/sh
set -eu
here=$(cd "$(dirname "$0")" && pwd)
area=${3:-podgorica}
style="$here/style"
heap=1g
case "$area" in
    podgorica) tile=63240001; family=9221; title=Podgorica ;;
    virpazar) tile=63240002; family=9222; title=Virpazar ;;
    montenegro) tile=63240003; family=9223; title=Montenegro; style="$style/montenegro"; heap=2g ;;
    *) echo "Choose podgorica, virpazar or montenegro" >&2; exit 1 ;;
esac
"${M9_PYTHON:-python3}" "$here/extract.py" "$1" "$area" > "$area.osm"
java "-Xmx$heap" -jar "$2" --style-file="$style" --mapname="$tile" --family-id="$family" \
    --description="$title" --code-page=1252 --lower-case --copyright-message="© OpenStreetMap contributors" \
    --gmapsupp "$area.osm"
