# Virpazar and Podgorica vector maps

The **Virpazar** profile covers Lake Skadar’s western shore, including wetlands,
woodland and campsites. The **Podgorica** profile shows a denser street network,
river crossings and city services.

<p align="center">
  <img src="../../../../images/m9/thinknode-m9-maps.png" width="760" alt="ThinkNode M9 mockups showing M-2 across Lake Skadar and the M-2 and M-4 junction in Podgorica">
</p>

*Both displays show 320 × 240 emulator captures from the generated IMG files.*

## Load a map

**Only vector maps are supported.** The M9 no longer loads PNG tiles or raster PMTiles archives.
Place the generated file at `/Garmin/gmapsupp.img` on microSD. Open Map to use
the current position or the IMG bounds center before acquiring a fix. Use the
arrow keys to pan and + or - to zoom. Press **T** or the map key to switch between the SD map and the node map.
Press **L** to open or close the legend. Follow GPS keeps the local fix centered.
Panning suspends tracking. Press **C** to resume it without changing the zoom.

Use **one IMG at a time**. Each build creates a file named `gmapsupp.img`.
Keep the two outputs in separate folders and back up any existing file on the card.

## Build

Download the [Montenegro PBF from Geofabrik](https://download.geofabrik.de/europe/montenegro/index.html)
and [mkgmap](https://www.mkgmap.org.uk/download/mkgmap.html).
Use Java 11 or later and Python 3 with osmium and shapely. From an empty
output directory run

```sh
sh /path/to/ELECROW-ThinkNode-M9/maps/build.sh montenegro.osm.pbf /path/to/mkgmap.jar virpazar
```

Replace `virpazar` with `podgorica` for the city profile. Podgorica remains
the default if the third argument is omitted. Both examples used mkgmap r4924.
The extractor clips the Montenegro PBF, splits polygons at interior rings,
transliterates names to ASCII, and exports points from both individual nodes
and tagged areas. It keeps one road reference per way, preferring `ref` over
`int_ref`. The style writes it before the road name in the IMG label.
Retain the derived database and attribution with distributed maps.

## Reading the map

![Map key](../../../../images/m9/legend.png)

The white pointer in the upper left indicates north. The black triangle follows
the M9’s course. The header matches moving fixes to nearby road segments with
a compatible direction. This is a local approximation, particularly at junctions.
The match never moves the GPS fix. The index holds up to 36 names and 180
segments and is rebuilt only when the base map changes.

Wetlands use reeds and blue strokes. Other patterns distinguish scrub,
farmland, cemeteries, rock and sand. POI visibility depends on zoom, source
tags and available screen space. A medical icon can represent a hospital,
clinic or doctor's office. The drinking water mark requires an OSM tag
identifying drinking water. A spring icon alone does not imply potability.
Beds and tents indicate accommodation and campsites. The local extract may
omit services and cannot establish availability, hours or access.

## Supported IMG subset

The reader targets a single classic unencrypted mkgmap family with contiguous
TRE, RGN and LBL sections, 8-bit labels, standard objects, no routing index and
the feature codes in `style/`. It draws roads, paths, rail, water, parks, forest,
industrial land, selected place names and points of interest. The screen
projection approximates Mercator around the viewport center. The sample
profiles cover Virpazar and the western shore of Lake Skadar, or Podgorica
and surrounding settlements. They omit building footprints.

The layers draw terrain, road outlines, street fills and major road fills in
separate passes across all intersecting subdivisions. This prevents a road end
cap from covering adjacent segments. The palette and north-up convention are
inspired by the [Garmin Quest 2 map page](https://static.garmin.com/pumac/FJCruiserQuest_ownersmanual.pdf#page=33).

Multi-map archives, NT/GMP, arbitrary TYP styles, routing and turn instructions
are outside this profile. The M9 reads only `/Garmin/gmapsupp.img` from microSD.
The node map remains available without a card.

## Attribution

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright)
under the [Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
Both filtered databases are provided under the same license. The simulated
node markers are test fixtures and are not part of the OpenStreetMap data.
