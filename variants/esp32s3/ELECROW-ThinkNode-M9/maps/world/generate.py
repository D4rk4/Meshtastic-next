#!/usr/bin/env python3
"""Build the M9 world IMG from pinned Natural Earth data and mkgmap r4924."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess
import tempfile
import unicodedata
from urllib.request import urlopen
from xml.sax.saxutils import quoteattr
from zipfile import ZipFile

from shapely.geometry import box, shape


ROOT = Path(__file__).resolve().parent
REVISION = "ca96624a56bd078437bca8184e78163e5039ad19"
DATA_URL = f"https://raw.githubusercontent.com/nvkelso/natural-earth-vector/{REVISION}/geojson/ne_50m_"
LAYERS = {
    "land": "e874b27a51d146452be360cafb3cc50c86001074a67d534113e6534682f9826b",
    "lakes": "d350b75978b26fe839b797c2c529b2fb8f47fb3983c03f4964e36d5df9378a52",
    "admin_0_boundary_lines_land": "2faac4f6b34386f3d21b6e018cf151f241f00e5c936d44dd17d7d9bfb147fa48",
    "rivers_lake_centerlines": "f286e0ce978fde999ca2d7a78c764be08542e19b63cded52b05c12d5173ccc51",
    "populated_places_simple": "8e70756b39fae9bcdc1e332bfc510c024c5edd3a13203ffd20092ee37b61d978",
}
MKGMAP_URL = "https://www.mkgmap.org.uk/download/mkgmap-r4924.zip"
MKGMAP_ZIP_SHA = "b2170799b61a95d4fc258e8e4fb4e21396809e0390789178f94c77109f8e0d84"
MKGMAP_JAR_SHA = "8f1ebdc44e83ef147d6cef4d38f00001366e89e57b3a92623110689622bde527"
# The buffer keeps low-resolution rounding beyond the Mercator poles.
WORLD = box(-179.9999, -85.08, 179.9999, 85.08)
MAX_POINTS = 240


def checked(data, expected, label):
    actual = hashlib.sha256(data).hexdigest()
    if actual != expected:
        raise ValueError(f"{label}: expected SHA-256 {expected}, got {actual}")
    return data


def fetch(url, expected):
    with urlopen(url, timeout=60) as response:
        return checked(response.read(), expected, url)


def polygons(geometry):
    if geometry.is_empty:
        return
    if geometry.geom_type == "Polygon":
        yield geometry
    elif hasattr(geometry, "geoms"):
        for part in geometry.geoms:
            yield from polygons(part)


def split_windows(polygon):
    west, south, east, north = polygon.bounds
    if polygon.interiors:
        left, bottom, right, top = polygon.interiors[0].bounds
        vertical = right - left >= top - bottom
        cut = (left + right) / 2 if vertical else (bottom + top) / 2
    else:
        vertical = east - west >= north - south
        cut = (west + east) / 2 if vertical else (south + north) / 2
    return (box(west, south, cut, north), box(cut, south, east, north)) if vertical else (
        box(west, south, east, cut), box(west, cut, east, north)
    )


def split_polygon(polygon, depth=0):
    if polygon.is_empty:
        return
    if depth > 30:
        raise ValueError(f"Unable to split polygon at {polygon.bounds}")
    if not polygon.interiors and len(polygon.exterior.coords) <= MAX_POINTS:
        yield polygon
        return
    for window in split_windows(polygon):
        for part in polygons(polygon.intersection(window)):
            yield from split_polygon(part, depth + 1)


def tiled(polygon):
    west, south, east, north = polygon.bounds
    for x in range(max(-180, 10 * math.floor(west / 10)), min(180, 10 * math.ceil(east / 10)), 10):
        for y in range(max(-90, 10 * math.floor(south / 10)), min(90, 10 * math.ceil(north / 10)), 10):
            for part in polygons(polygon.intersection(box(x, y, x + 10, y + 10))):
                yield from split_polygon(part)


def lines(geometry):
    if geometry.is_empty:
        return
    if geometry.geom_type == "LineString":
        yield geometry
    elif hasattr(geometry, "geoms"):
        for part in geometry.geoms:
            yield from lines(part)


def ascii_name(value):
    return unicodedata.normalize("NFKD", value or "").encode("ascii", "ignore").decode().strip()


class Osm:
    def __init__(self):
        self.nodes = {}
        self.ways = []
        self.places = []

    def node(self, x, y):
        coord = (round(x, 7), round(y, 7))
        return self.nodes.setdefault(coord, len(self.nodes) + 1)

    def way(self, coords, kind):
        ids = [self.node(x, y) for x, y in coords]
        if len(set(ids)) >= (3 if kind in ("land", "lake") else 2):
            self.ways.append((ids, kind))

    def add_place(self, geometry, properties):
        if geometry.is_empty:
            return
        title = ascii_name(properties.get("nameascii") or properties.get("name"))
        if title:
            self.places.append((geometry.x, geometry.y, "capital" if properties.get("adm0cap") else "city", title))

    def add_layer(self, name, data):
        kind = {"land": "land", "lakes": "lake", "admin_0_boundary_lines_land": "boundary",
                "rivers_lake_centerlines": "river", "populated_places_simple": "city"}[name]
        for feature in data["features"]:
            geometry = shape(feature["geometry"]).intersection(WORLD)
            if kind == "city":
                self.add_place(geometry, feature["properties"])
            elif kind in ("land", "lake"):
                for polygon in polygons(geometry):
                    for part in tiled(polygon):
                        self.way(part.exterior.coords, kind)
            else:
                for line in lines(geometry):
                    self.way(line.coords, kind)

    def write(self, path):
        with path.open("w", encoding="utf-8", newline="\n") as out:
            print('<osm version="0.6" generator="M9 World" attribution="Natural Earth, public domain">', file=out)
            for (x, y), node in self.nodes.items():
                print(f'<node id="{node}" lon="{x}" lat="{y}"/>', file=out)
            for node, (x, y, kind, title) in enumerate(self.places, len(self.nodes) + 1):
                print(f'<node id="{node}" lon="{x}" lat="{y}"><tag k="feature" v="{kind}"/>'
                      f'<tag k="name" v={quoteattr(title)}/></node>', file=out)
            for way, (nodes, kind) in enumerate(self.ways, 1):
                print(f'<way id="{way}">', file=out)
                for node in nodes:
                    print(f'<nd ref="{node}"/>', file=out)
                print(f'<tag k="feature" v="{kind}"/></way>', file=out)
            print('</osm>', file=out)


def normalize_img(path):
    image = bytearray(path.read_bytes())
    if image[16:22] != b"DSKIMG":
        raise ValueError("mkgmap did not produce an IMG")
    image[10:12] = bytes((1, 24))
    date = bytes((0xe8, 0x07, 1, 1, 0, 0, 0))
    image[57:64] = date
    block = 1 << (image[97] + image[98])
    for offset in range(image[64] * 512, len(image) - 511, 512):
        entry = image[offset:offset + 512]
        if entry[0] != 1:
            break
        kind = bytes(entry[9:12])
        if entry[17] or kind not in (b"TRE", b"RGN", b"LBL", b"SRT"):
            continue
        start = int.from_bytes(entry[32:34], "little") * block
        if image[start + 2:start + 9] != b"GARMIN ":
            raise ValueError(f"Unexpected {kind!r} header")
        image[start + 14:start + 21] = date
    path.write_bytes(image)


def build(jar, data_dir, destination):
    with tempfile.TemporaryDirectory(prefix="m9-world-") as temporary:
        work = Path(temporary)
        if jar is None:
            archive = work / "mkgmap.zip"
            archive.write_bytes(fetch(MKGMAP_URL, MKGMAP_ZIP_SHA))
            with ZipFile(archive) as source:
                source.extractall(work)
            jar = work / "mkgmap-r4924" / "mkgmap.jar"
        checked(jar.read_bytes(), MKGMAP_JAR_SHA, str(jar))
        osm = Osm()
        for layer, digest in LAYERS.items():
            data = (checked((data_dir / f"{layer}.json").read_bytes(), digest, layer) if data_dir else
                    fetch(DATA_URL + layer + ".geojson", digest))
            osm.add_layer(layer, json.loads(data))
        osm.write(work / "world.osm")
        command = ["java", "-Xmx1g", "-jar", str(jar), f"--style-file={ROOT / 'style'}", "--mapname=63249999",
                   "--family-id=9229", "--description=M9 World", "--code-page=1252", "--lower-case",
                   "--copyright-message=Natural Earth public domain", "--max-jobs=1",
                   "--no-merge-lines", "--min-size-polygon=0", "--transparent", "--gmapsupp", "world.osm"]
        subprocess.run(command, cwd=work, check=True, env={**os.environ, "TZ": "UTC", "LC_ALL": "C"})
        image = work / "gmapsupp.img"
        normalize_img(image)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(image.read_bytes())
        print(f"Wrote {destination} ({destination.stat().st_size} bytes)")


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog="Requires Java 11+ and Python with shapely==2.1.2.")
    parser.add_argument("--mkgmap", type=Path, help="mkgmap r4924 jar; downloads the pinned archive if omitted")
    parser.add_argument("--data-dir", type=Path, help="directory of pinned <layer>.json files; downloads them if omitted")
    parser.add_argument("--output", type=Path, default=ROOT / "gmapbmap.img", help="destination IMG")
    args = parser.parse_args()
    build(args.mkgmap.resolve() if args.mkgmap else None, args.data_dir.resolve() if args.data_dir else None,
          args.output.resolve())


if __name__ == "__main__":
    main()
