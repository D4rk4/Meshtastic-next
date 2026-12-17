"""Pin the Montenegro narrow-water threshold and protect ordinary ponds."""

import math
import unittest

from map_detail import terrain_layers, water_kind
from shapely.geometry import MultiPolygon, Point, box


def rectangle(width, length, latitude=42.4):
    lon_scale = 111320 * math.cos(math.radians(latitude))
    return box(19, latitude, 19 + width / lon_scale, latitude + length / 111320)


class WaterKindTest(unittest.TestCase):
    def test_long_narrow_water_waits_for_detailed_zoom(self):
        self.assertEqual(water_kind(rectangle(10, 1000)), "water_narrow")
        self.assertEqual(water_kind(rectangle(11, 100)), "water_narrow")

    def test_wide_water_and_small_round_ponds_remain_visible(self):
        self.assertEqual(water_kind(rectangle(14, 1000)), "water")
        self.assertEqual(water_kind(rectangle(8, 24)), "water")
        small_pond = Point(19, 42.4).buffer(0.00004)
        self.assertEqual(water_kind(small_pond), "water")

    def test_distinct_parts_of_one_relation_get_independent_levels(self):
        lake = box(19.05, 42.39, 19.1, 42.42)
        shape = MultiPolygon([lake, rectangle(10, 1000)])
        self.assertEqual(
            [kind for _, kind in terrain_layers(shape, "water")],
            ["water_major", "water_narrow"],
        )

    def test_boundary_degenerate_geometry_does_not_fail(self):
        self.assertEqual(water_kind(Point(19, 42.4)), "water")
        self.assertEqual(water_kind(Point(19, 42.4).buffer(0)), "water")
        self.assertEqual(water_kind(box(0, 0, 0.05, 0.01)), "water_major")
        self.assertEqual(water_kind(rectangle(0.8, 200)), "water_narrow")


if __name__ == "__main__":
    unittest.main()
