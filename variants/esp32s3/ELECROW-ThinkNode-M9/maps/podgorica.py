"""Extract a city-sized OSM layer from the Montenegro PBF for mkgmap."""

import sys
import unicodedata
from xml.sax.saxutils import quoteattr

import osmium
from shapely import from_wkb
from shapely.geometry import LineString, box

bounds = box(19.165, 42.355, 19.355, 42.505)
nodes = {}
pois = []
ways = []
factory = osmium.geom.WKBFactory()


def name(tags):
    s = tags.get("name:sr-Latn") or tags.get("name:en") or tags.get("name", "")
    return unicodedata.normalize("NFKD", s.replace("đ", "dj").replace("Đ", "Dj")).encode("ascii", "ignore").decode().strip()


def node(x, y):
    return nodes.setdefault((round(x, 7), round(y, 7)), len(nodes) + 1)


def add(shape, kind, title):
    if shape.is_empty:
        return
    if hasattr(shape, "geoms"):
        for geo in shape.geoms:
            add(geo, kind, title)
        return
    if shape.geom_type == "Polygon":
        if shape.area < 1e-7:
            return
        coords = shape.exterior.coords
    elif shape.geom_type == "LineString":
        coords = shape.coords
    else:
        return
    ways.append(([node(x, y) for x, y in coords], kind, title))


fp = osmium.FileProcessor(sys.argv[1]).with_locations().with_areas()
for item in fp:
    t = item.tags
    if item.is_node():
        if not (19.165 < item.lon < 19.355 and 42.355 < item.lat < 42.505):
            continue
        if t.get("place") in ("city", "town", "suburb", "village", "neighbourhood"):
            kind = "city" if t["place"] == "city" else "place"
        elif t.get("amenity") in ("fuel", "hospital", "parking", "pharmacy"):
            kind = t["amenity"]
        else:
            continue
        pois.append((item.lon, item.lat, kind, name(t)))
    elif item.is_way():
        h = t.get("highway")
        if h in ("trunk", "motorway", "trunk_link", "motorway_link"):
            kind = "highway"
        elif h in ("primary", "secondary", "primary_link", "secondary_link"):
            kind = "main"
        elif h in ("tertiary", "tertiary_link"):
            kind = "arterial"
        elif h in ("residential", "unclassified", "living_street"):
            kind = "street"
        elif h in ("service", "pedestrian", "footway", "path", "track", "cycleway"):
            kind = "path"
        elif t.get("waterway") in ("river", "stream", "canal"):
            kind = t["waterway"]
        elif t.get("railway") == "rail":
            kind = "rail"
        else:
            continue
        if len(item.nodes) < 2:
            continue
        if not any(19.155 < n.lon < 19.365 and 42.345 < n.lat < 42.515 for n in item.nodes):
            continue
        line = LineString([(n.lon, n.lat) for n in item.nodes])
        add(line.intersection(bounds), kind, name(t))
    elif item.is_area():
        if t.get("natural") == "water" or t.get("waterway") == "riverbank":
            kind = "water"
        elif t.get("natural") == "wood" or t.get("landuse") == "forest":
            kind = "forest"
        elif t.get("leisure") in ("park", "garden", "pitch") or t.get("landuse") in ("grass", "meadow", "recreation_ground"):
            kind = "park"
        elif t.get("landuse") in ("industrial", "commercial"):
            kind = "industry"
        else:
            continue
        poly = from_wkb(factory.create_multipolygon(item))
        if poly.intersects(bounds):
            add(poly.buffer(0).intersection(bounds), kind, name(t))


def tags(kind, title):
    return f'<tag k="feature" v="{kind}"/><tag k="name" v={quoteattr(title)}/>'


print('<osm version="0.6" generator="M9" attribution="© OpenStreetMap contributors" license="https://opendatacommons.org/licenses/odbl/1-0/">')
print('<bounds minlon="19.165" minlat="42.355" maxlon="19.355" maxlat="42.505"/>')
for (x, y), i in nodes.items():
    print(f'<node id="{i}" lon="{x}" lat="{y}"/>')
for i, (x, y, kind, title) in enumerate(pois, len(nodes) + 1):
    print(f'<node id="{i}" lon="{x}" lat="{y}">{tags(kind, title)}</node>')
for i, (ids, kind, title) in enumerate(ways, 1):
    print(f'<way id="{i}">' + "".join(f'<nd ref="{n}"/>' for n in ids) + tags(kind, title) + "</way>")
print('</osm>')
