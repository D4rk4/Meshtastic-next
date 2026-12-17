"""Generate scale-dependent polygons on the host for the Montenegro IMG."""

from math import cos, dist, radians

from shapely import affinity, get_parts
from shapely.ops import unary_union

LAND_COVER = {"grass", "scrub", "farm", "forest", "park"}
LAND_RADIUS_M = 15
MIN_SPUR_M = 100
WATER_WIDTH_M = 12


def axes(polygon):
    rectangle = polygon.minimum_rotated_rectangle
    if rectangle.geom_type != "Polygon":
        return 0, 0
    a, b, c = rectangle.exterior.coords[:3]
    return sorted((dist(a, b), dist(b, c)))


def projected(shape):
    sx = 111320 * cos(radians(shape.centroid.y))
    sy = 111320
    return affinity.scale(shape, sx, sy, origin=(0, 0)), sx, sy


def water_kind(shape):
    if shape.geom_type != "Polygon" or shape.is_empty:
        return "water"
    if shape.area >= 0.0005:
        return "water_major"
    metric, _, _ = projected(shape)
    # Twice the area divided by the perimeter estimates the width of a long strip.
    if not metric.length or 2 * metric.area / metric.length > WATER_WIDTH_M:
        return "water"
    short, long = axes(metric)
    return "water_narrow" if short > 0 and long >= 5 * short else "water"


def long_spur(part):
    if not part.area or part.length < MIN_SPUR_M * 2:
        return False
    short, long = axes(part)
    return (
        long >= MIN_SPUR_M
        and long >= 4 * short
        and part.area <= LAND_RADIUS_M * part.length
    )


def overview_land(metric):
    """Return a coarser polygon in metres, or None when no change is needed."""
    if metric.length < 2 * MIN_SPUR_M:
        return None
    # Opening identifies narrow extensions. Remove only long strips, preserving
    # the original boundary everywhere else, including holes and small corners.
    core = metric.buffer(-LAND_RADIUS_M, quad_segs=2).buffer(LAND_RADIUS_M, quad_segs=2)
    fringe = metric.difference(core)
    strips = [part for part in get_parts(fringe) if long_spur(part)]
    return metric.difference(unary_union(strips)) if strips else None


def terrain_layers(shape, kind):
    """Measure whole components before IMG ring splitting creates small pieces."""
    if kind != "water" and kind not in LAND_COVER:
        yield shape, kind
    elif hasattr(shape, "geoms"):
        for part in shape.geoms:
            yield from terrain_layers(part, kind)
    elif kind == "water":
        yield shape, water_kind(shape)
    elif shape.area:
        metric, sx, sy = projected(shape)
        coarse = overview_land(metric)
        if coarse is None:
            yield shape, kind
        else:
            if not coarse.is_empty:
                # Inverse projection can collapse almost coincident edges.
                restored = affinity.scale(coarse, 1 / sx, 1 / sy, origin=(0, 0))
                yield restored.buffer(0).simplify(
                    0.000001, preserve_topology=True
                ), kind + "_overview"
            yield shape, kind + "_detail"
