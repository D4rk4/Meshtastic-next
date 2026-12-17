"""Small-scale land simplification must preserve broad areas and holes."""

import unittest
from pathlib import Path

from map_detail import LAND_COVER, axes, long_spur, overview_land, terrain_layers
from shapely import affinity
from shapely.geometry import MultiPolygon, Point, box


class LandDetailTest(unittest.TestCase):
    def test_long_spur_hidden_without_removing_meadow_or_hole(self):
        main = box(0, 0, 200, 200).difference(box(60, 50, 90, 90))
        meadow = main.union(box(80, -280, 104, 0))
        result = overview_land(meadow)
        self.assertIsNotNone(result)
        self.assertFalse(result.covers(Point(92, -140)))
        self.assertTrue(result.covers(Point(92, 40)))
        self.assertFalse(result.covers(Point(75, 75)))
        self.assertLess(result.difference(meadow).area, 1e-6)

    def test_diagonal_strip_and_wide_strip(self):
        strip = affinity.rotate(box(0, 0, 20, 220), 37)
        self.assertTrue(overview_land(strip).is_empty)
        self.assertIsNone(overview_land(box(0, 0, 40, 220)))

    def test_preserve_compact_greens_and_short_edges(self):
        self.assertIsNone(overview_land(box(0, 0, 24, 24)))
        self.assertIsNone(overview_land(box(0, 0, 9, 60)))

    def test_return_full_meadow_at_detail_zoom(self):
        main = box(0, 0, 200, 200)
        meadow = main.union(box(80, -280, 104, 0))
        geographic = affinity.translate(
            affinity.scale(meadow, 1 / 82400, 1 / 111320, origin=(0, 0)), 19, 42.3
        )
        for kind in LAND_COVER:
            layers = {name: area for area, name in terrain_layers(geographic, kind)}
            self.assertEqual(set(layers), {kind + "_overview", kind + "_detail"})
            self.assertTrue(layers[kind + "_detail"].equals_exact(geographic, 0))
            self.assertTrue(layers[kind + "_overview"].is_valid)
            coarse = layers[kind + "_overview"]
            self.assertGreater(coarse.area, geographic.area * 0.80)
            self.assertLess(coarse.area, geographic.area * 0.95)
            self.assertLess(coarse.difference(geographic).area, 1e-10)

    def test_strip_limits_and_degenerate_parts(self):
        self.assertEqual(axes(Point(0, 0)), (0, 0))
        self.assertTrue(long_spur(box(0, 0, 25, 100)))
        self.assertFalse(long_spur(box(0, 0, 24, 99)))
        self.assertFalse(long_spur(box(0, 0, 26, 100)))
        self.assertFalse(long_spur(box(0, 0, 40, 240)))
        self.assertTrue(long_spur(box(0, 0, 36, 180)))
        self.assertFalse(long_spur(box(0, 0, 36.1, 180)))

    def test_split_multipolygon_without_changing_lakes_or_marshes(self):
        strip = box(19, 42, 19.0001, 42.002)
        pond = box(19.01, 42, 19.011, 42.001)
        water = MultiPolygon([strip, pond])
        self.assertEqual(
            [k for _, k in terrain_layers(water, "water")], ["water_narrow", "water"]
        )
        for kind in ("water_major", "wetland", "sand"):
            self.assertEqual(list(terrain_layers(water, kind)), [(water, kind)])
        self.assertEqual(
            list(terrain_layers(strip, "grass")), [(strip, "grass_detail")]
        )
        self.assertEqual(list(terrain_layers(pond, "park")), [(pond, "park")])

    def test_map_styles_keep_original_minimum_resolution(self):
        style = Path(__file__).parent / "style"
        source = (style / "polygons").read_text()
        country = (style / "montenegro/polygons").read_text().splitlines()
        for kind in LAND_COVER:
            rule = next(
                row for row in source.splitlines() if row.startswith(f"feature={kind} ")
            )
            self.assertIn(
                rule.replace(kind, kind + "_overview").replace("]", "-22]"), country
            )
            prefix = rule.replace(kind, kind + "_detail").split("resolution")[0]
            self.assertIn(prefix + "resolution 24]", country)
        self.assertIn("feature=water_narrow [0x3c resolution 24]", country)


if __name__ == "__main__":
    unittest.main()
