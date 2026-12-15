# Podgorica vector map

Place the generated file at `/Garmin/gmapsupp.img` on microSD. Open Map to use
the current position or the IMG bounds center before acquiring a fix. Use the
arrow keys to pan and + or - to zoom. T switches to the node map. Pressing the
map key while viewing the SD map cycles through the available styles.

## Build

Download the [Montenegro PBF from Geofabrik](https://download.geofabrik.de/europe/montenegro/index.html)
and [mkgmap](https://www.mkgmap.org.uk/download/mkgmap.html).
Use Java 11 or later and Python 3 with osmium and shapely. From an empty
output directory run

```sh
sh /path/to/ELECROW-ThinkNode-M9/maps/build.sh montenegro.osm.pbf /path/to/mkgmap.jar
```

The example used mkgmap r4924. The extractor clips the city and adjacent
settlements, filters geometry to the supplied style, simplifies names for the
bitmap font and emits a derived OSM XML file. It omits inner polygon rings and
buildings. Retain the derived database and attribution with distributed maps.

## Supported IMG subset

The reader targets a single classic unencrypted mkgmap family with contiguous
TRE, RGN and LBL sections, 8-bit labels, standard objects, no routing index and
the feature codes in `style/`. It draws roads, paths, rail, water, parks, forest,
industrial land, selected place names and POIs. P marks parking, F marks fuel,
H marks a pharmacy and the red cross indicates a hospital. Names are transliterated
to ASCII where possible. The local screen projection approximates Mercator
around the viewport center. Center this city map on Podgorica for best results.

The layers draw terrain, road outlines, street fills and major road fills in
separate passes across all intersecting subdivisions. This prevents a road end
cap from covering adjacent segments. The palette and north-up convention are
inspired by the [Garmin Quest 2 map page](https://static.garmin.com/pumac/FJCruiserQuest_ownersmanual.pdf#page=33).

Multi-map archives, NT/GMP, arbitrary TYP styles, routing and turn instructions
are outside this profile. PNG tiles at `/map/<style>/<z>/<x>/<y>.png` and
raster PMTiles v3 at `/map/<style>/<style>.pmtiles` are separate options.
Raster tiles must be 256 pixels square. The PMTiles reader accepts uncompressed
PNG payloads with raw or gzip directories up to 512 KiB.

## Attribution

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright)
under the [Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
The filtered Podgorica database is provided under the same license. The simulated
node markers are test fixtures and are not part of the OpenStreetMap data.
