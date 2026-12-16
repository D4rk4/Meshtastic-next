"""Pin hole handling, OSM conversion, and the optional full IMG rebuild."""

import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from xml.etree import ElementTree

from shapely.geometry import Point, Polygon, box, mapping
from shapely.ops import unary_union

from generate import ROOT, WORLD, Osm, build, checked, split_polygon


class PolygonConversionTest(unittest.TestCase):
    def test_holes_are_cut_without_losing_land_or_filling_islands(self):
        polygon = Polygon(
            [(0, 0), (12, 0), (12, 10), (0, 10)],
            [[(2, 2), (4, 2), (4, 4), (2, 4)], [(7, 5), (10, 5), (10, 8), (7, 8)]],
        )
        pieces = list(split_polygon(polygon))
        self.assertTrue(pieces)
        self.assertTrue(all(not piece.interiors and len(piece.exterior.coords) <= 240 for piece in pieces))
        self.assertAlmostEqual(unary_union(pieces).symmetric_difference(polygon).area, 0, places=9)

    def test_large_rings_are_split_and_world_edges_are_clipped(self):
        polygon = Point(0, 0).buffer(1, quad_segs=128)
        pieces = list(split_polygon(polygon))
        self.assertTrue(all(len(piece.exterior.coords) <= 240 for piece in pieces))
        self.assertAlmostEqual(unary_union(pieces).symmetric_difference(polygon).area, 0, places=9)
        crossing = box(179, -2, 181, 2).intersection(WORLD)
        clipped = list(split_polygon(crossing))
        self.assertTrue(all(piece.bounds[2] < 180 for piece in clipped))
        self.assertAlmostEqual(unary_union(clipped).symmetric_difference(crossing).area, 0, places=9)
        self.assertTrue(WORLD.contains(Point(0, -85.05112878)))
        self.assertFalse(WORLD.contains(Point(0, -85.09)))

    def test_split_depth_limit_stops_unbounded_recursion(self):
        small = box(0, 0, 1, 1)
        self.assertEqual(list(split_polygon(small, depth=30)), [small])
        with self.assertRaises(ValueError):
            list(split_polygon(Point(0, 0).buffer(1, quad_segs=128), depth=30))

    def test_osm_ways_preserve_lake_islands_and_escape_place_names(self):
        lake = Polygon([(1, 1), (9, 1), (9, 9), (1, 9)], [[(3, 3), (6, 3), (6, 6), (3, 6)]])
        data = Osm()
        data.add_layer("lakes", {"features": [{"geometry": mapping(lake)}]})
        data.add_layer("populated_places_simple", {"features": [
            {"geometry": mapping(Point(5, 5)), "properties": {"nameascii": "A & B", "adm0cap": 1}},
            {"geometry": mapping(Point(5, 86)), "properties": {"nameascii": "Outside"}},
        ]})
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "world.osm"
            data.write(path)
            root = ElementTree.parse(path).getroot()
        nodes = {node.attrib["id"]: (float(node.attrib["lon"]), float(node.attrib["lat"]))
                 for node in root.findall("node")}
        pieces = [Polygon([nodes[ref.attrib["ref"]] for ref in way.findall("nd")]) for way in root.findall("way")]
        self.assertTrue(all(int(node) > 0 for node in nodes))
        self.assertTrue(all(int(way.attrib["id"]) > 0 for way in root.findall("way")))
        self.assertAlmostEqual(unary_union(pieces).symmetric_difference(lake).area, 0, places=9)
        self.assertEqual([tag.attrib["v"] for tag in root.findall("node/tag[@k='name']")], ["A & B"])

    def test_input_hash_rejects_modified_data(self):
        expected = hashlib.sha256(b"original").hexdigest()
        self.assertEqual(checked(b"original", expected, "data"), b"original")
        with self.assertRaises(ValueError):
            checked(b"modified", expected, "data")

    @unittest.skipUnless(os.environ.get("M9_WORLD_TEST_JAR") and os.environ.get("M9_WORLD_TEST_DATA"),
                         "set M9_WORLD_TEST_JAR and M9_WORLD_TEST_DATA for a full offline rebuild")
    def test_rebuild_matches_bundled_img(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "new" / "nested" / "world.img"
            build(Path(os.environ["M9_WORLD_TEST_JAR"]), Path(os.environ["M9_WORLD_TEST_DATA"]), image)
            self.assertEqual(image.read_bytes(), (ROOT / "gmapbmap.img").read_bytes())

    @unittest.skipUnless(os.environ.get("M9_WORLD_TEST_JAR") and os.environ.get("M9_WORLD_TEST_DATA"),
                         "set M9_WORLD_TEST_JAR and M9_WORLD_TEST_DATA for a full offline rebuild")
    def test_mkgmap_failure_is_reported(self):
        with tempfile.TemporaryDirectory() as directory:
            java = Path(directory) / "java"
            java.write_text("#!/bin/sh\nexit 42\n")
            java.chmod(0o755)
            with patch.dict(os.environ, {"PATH": directory}):
                with self.assertRaises(subprocess.CalledProcessError):
                    build(Path(os.environ["M9_WORLD_TEST_JAR"]), Path(os.environ["M9_WORLD_TEST_DATA"]),
                          Path(directory) / "world.img")


if __name__ == '__main__':
    unittest.main()
