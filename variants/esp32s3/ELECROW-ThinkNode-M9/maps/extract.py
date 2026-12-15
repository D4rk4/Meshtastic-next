"""Extract a bounded OSM region from the Montenegro PBF for mkgmap."""

import re
import sys
import unicodedata
from xml.sax.saxutils import quoteattr

import osmium
from shapely import from_wkb
from shapely.geometry import LineString, box

regions = {
    "podgorica": (19.165, 42.355, 19.355, 42.505),
    "virpazar": (19.015, 42.17, 19.18, 42.32),
}
west, south, east, north = regions[sys.argv[2]]
bounds = box(west, south, east, north)
nodes = {}
pois = []
ways = []
factory = osmium.geom.WKBFactory()


def name(tags):
    s = tags.get("name:sr-Latn") or tags.get("name:en") or tags.get("name", "")
    return unicodedata.normalize("NFKD", s.replace("đ", "dj").replace("Đ", "Dj")).encode("ascii", "ignore").decode().strip()


def node(x, y):
    return nodes.setdefault((round(x, 7), round(y, 7)), len(nodes) + 1)


def add(shape, kind, title, ref=""):
    if shape.is_empty:
        return
    if hasattr(shape, "geoms"):
        for geo in shape.geoms:
            add(geo, kind, title, ref)
        return
    if shape.geom_type == "Polygon":
        if shape.area < 1e-8:
            return
        # Classic IMG rings are independent. Split around islands instead of
        # filling the holes of lake and marsh polygons.
        if shape.interiors:
            ring = shape.interiors[0]
            cut = (ring.bounds[0] + ring.bounds[2]) / 2
            for window in (box(west, south, cut, north), box(cut, south, east, north)):
                add(shape.intersection(window), kind, title, ref)
            return
        coords = shape.exterior.coords
    elif shape.geom_type == "LineString":
        coords = shape.coords
    else:
        return
    ways.append(([node(x, y) for x, y in coords], kind, title, ref))


def poi(t):
    if t.get("access") in ("private", "no"):
        return None
    amenity = t.get("amenity")
    tourism = t.get("tourism")
    if t.get("drinking_water") not in ("no", "untreated", "conditional") and (
        amenity == "drinking_water" or t.get("drinking_water") == "yes"
    ):
        return "drinking_water"
    if amenity in ("fuel", "hospital", "police", "fire_station", "parking", "pharmacy",
                   "bus_station", "atm", "restaurant", "cafe", "toilets"):
        return amenity
    if amenity in ("clinic", "doctors") or t.get("healthcare") in ("clinic", "doctor", "hospital"):
        return "hospital"
    if tourism in ("hotel", "motel", "hostel", "guest_house", "alpine_hut", "wilderness_hut"):
        return "lodging"
    if tourism in ("camp_site", "caravan_site"):
        return "camp"
    if tourism == "apartment":
        return "apartment"
    if tourism in ("viewpoint", "information") and t.get("information") != "guidepost":
        return tourism
    if t.get("railway") == "station":
        return "bus_station"
    if t.get("shop") in ("supermarket", "convenience"):
        return "food"
    if t.get("natural") in ("peak", "spring"):
        return t["natural"]
    return None


def terrain(t):
    land, natural = t.get("landuse"), t.get("natural")
    if natural in ("wetland", "marsh") or t.get("wetland"):
        return "wetland"
    if natural == "water" or t.get("waterway") == "riverbank" or land in ("reservoir", "basin"):
        return "water"
    if natural == "wood" or land in ("forest", "wood"):
        return "forest"
    if natural in ("bare_rock", "scree", "shingle"):
        return "rock"
    if natural in ("scrub", "heath"):
        return "scrub"
    if natural in ("sand", "beach"):
        return "sand"
    if natural == "grassland" or land in ("grass", "meadow", "recreation_ground"):
        return "grass"
    if land in ("farmland", "vineyard", "orchard"):
        return "farm"
    if t.get("leisure") in ("park", "garden", "pitch"):
        return "park"
    if land == "cemetery" or t.get("amenity") == "grave_yard":
        return "cemetery"
    if land in ("industrial", "commercial", "retail"):
        return "industry"
    return None


fp = osmium.FileProcessor(sys.argv[1]).with_locations().with_areas()
for item in fp:
    t = item.tags
    if item.is_node():
        if not (west < item.lon < east and south < item.lat < north):
            continue
        if t.get("place") in ("city", "town", "suburb", "village", "neighbourhood"):
            kind = "city" if t["place"] in ("city", "town") or t.get("name") == "Virpazar" else "place"
        else:
            kind = poi(t)
        if kind:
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
        if not any(west-.01 < n.lon < east+.01 and south-.01 < n.lat < north+.01 for n in item.nodes):
            continue
        line = LineString([(n.lon, n.lat) for n in item.nodes])
        ref = ""
        if kind in ("highway", "main", "arterial"):
            for value in (t.get("ref", ""), t.get("int_ref", "")):
                route = value.split(";")[0].replace(" ", "").upper()
                if re.fullmatch(r"[A-Z]{1,2}-?[0-9]{1,4}(?:[.][0-9]|[A-Z])?", route):
                    ref = route
                    break
        add(line.intersection(bounds), kind, name(t), ref)
    elif item.is_area():
        kind, point = terrain(t), poi(t)
        if not (kind or point) or not item.num_rings()[0]:
            continue
        poly = from_wkb(factory.create_multipolygon(item))
        if not poly.intersects(bounds):
            continue
        if point:
            pos = poly.representative_point()
            if bounds.contains(pos):
                pois.append((pos.x, pos.y, point, name(t)))
        if kind:
            clipped = poly.buffer(0).intersection(bounds).simplify(.000015, preserve_topology=True)
            if kind == "water" and clipped.area > .0001:
                print("Water area", name(t), clipped.area, file=sys.stderr)
            add(clipped, kind, name(t))


def tags(kind, title, ref=""):
    route = f'<tag k="ref" v={quoteattr(ref)}/>' if ref else ""
    return route + f'<tag k="feature" v="{kind}"/><tag k="name" v={quoteattr(title)}/>'


print('<osm version="0.6" generator="M9" attribution="© OpenStreetMap contributors" license="https://opendatacommons.org/licenses/odbl/1-0/">')
print(f'<bounds minlon="{west}" minlat="{south}" maxlon="{east}" maxlat="{north}"/>')
for (x, y), i in nodes.items():
    print(f'<node id="{i}" lon="{x}" lat="{y}"/>')
for i, (x, y, kind, title) in enumerate(pois, len(nodes) + 1):
    print(f'<node id="{i}" lon="{x}" lat="{y}">{tags(kind, title)}</node>')
for i, (ids, kind, title, ref) in enumerate(ways, 1):
    print(f'<way id="{i}">' + "".join(f'<nd ref="{n}"/>' for n in ids) + tags(kind, title, ref) + "</way>")
print('</osm>')
