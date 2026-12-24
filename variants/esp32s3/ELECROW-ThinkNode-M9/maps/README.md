# Montenegro and the built-in world map

This page describes [release **2026.12.24.10**](https://github.com/D4rk4/Meshtastic-next/releases/tag/2026.12.24.10). See the
[ThinkNode M9 user guide](../../../../manual/ThinkNode-M9-User-Guide.pdf) for all device controls.

The **Montenegro** profile covers the country in one classic Garmin IMG.
It uses the Geofabrik extract, with the OSM coastline and islands for sea fill.
The **Virpazar** profile covers Lake Skadar’s western shore, including wetlands,
woodland and campsites. The **Podgorica** profile shows a denser street network,
river crossings and city services.

<p align="center">
  <img src="../../../../images/m9/thinknode-m9-maps.png" width="760" alt="ThinkNode M9 mockups showing Virpazar and Lake Skadar, and Podgorica">
</p>

_Both displays show 320 × 240 esp-emu captures using the full Montenegro IMG. Node positions are simulated._

## Load a map

**Only vector maps are supported.** The M9 no longer loads PNG tiles or raster PMTiles archives.
Open **Map** to use the [Natural Earth](https://www.naturalearthdata.com/) world map in LittleFS.
For regional detail, place the generated file at `/Garmin/gmapsupp.img` on microSD.
The M9 uses the current position or the center of the regional IMG before acquiring a fix.
Regional detail appears automatically when the scale bar reaches **20 km**.
The world map remains visible outside regional coverage. Zoom out to return to the
world map alone. Use the arrow keys to pan and + or - to zoom. Enter toggles the
Up / Down keys between Pan and Zoom. Press **T** or the map key to switch
between the vector map and the node map.
Press **L** to open or close the legend. Follow GPS keeps the local fix centered.
Panning suspends tracking. Press **C** to resume it without changing the zoom.

### Share a card with MeshWork

The regional map and [MeshWork MW3.2](../slint/README.md#meshwork-and-the-microsd-cache) use separate files. Leave at least 256 KiB free for the block cache in addition to the space needed for maps. No regional map is required to use the cache.

**Keep the card private.** MeshWork can save readable conversation fragments in `/meshwork-dre-v1.dat` at the card root. If you want to use microSD for maps without writing MeshWork data, build the Slint target with `M9_MW32=0` and `M9_MW31=1`. This leaves any existing cache file on the card.

Wait for transfers to finish, then choose **Settings → Right → Storage → Eject SD** before removing the card. The world map remains available in LittleFS and MeshWork falls back to MW3.1 on its next cache access. After reinserting the card, choose **Mount SD**, then reopen **MeshWork → Link and queue** to check for **MW3.2** and **Ready**. Avoid **Repair SD** unless you have a backup and intend to format the card.

### Transfer a regional map over Wi-Fi

With Wi-Fi connected and microSD mounted, open **Settings**, press **Right**,
then choose **Storage > Receive map**. Hold Enter after reading the warning.
The screen shows the M9 IP address and port 2121, username `map` and a temporary
password. On a computer on the same network, upload a compatible IMG as
`gmapsupp.img` using passive FTP. For example, replace `M9_ADDRESS` below and
enter the displayed password when prompted:

```sh
curl --ftp-pasv --user map --upload-file gmapsupp.img ftp://M9_ADDRESS:2121/gmapsupp.img
```

The service accepts only that map file, up to 1 GiB. It stages the upload on
microSD, checks the IMG structure, and replaces the previous regional map only
after validation. Leave enough free card space for both maps during the transfer.
It stops after one successful upload; Back stops it earlier. The passive data
connection uses port 2122. **FTP sends the password and map without encryption**;
use only a trusted network. A structural check does not guarantee that the map
covers the desired area or renders every feature.

## Waypoints and guidance

After panning, the crosshair marks the map center. Hold **Enter** on either map
to mark that position. Set a name, description, icon and expiry, then choose
**Save or send**. Enter or Right opens a text field, Diacritic switches RU / EN,
Backspace deletes, and Enter saves the field. Left / Right changes the icon or
expiry. Expiry requires a valid device clock.

Choose **Save locally**, **Send to channel**, or **Send to node** and hold
Enter at the confirmation. The channel option uses the selected channel's
settings; direct sends use PKI and require the peer's public key. To keep and
send the same mark, save it first and then use **Forward**. Sending queues a
packet; delivery depends on the mesh.

Press **W** to list waypoints. Enter centers the selected point; Right opens its
card. When a waypoint is selected on the map, **D** also opens the card. Choose
**Show on map**, **Go To**, **Forward**, **Delete locally** or **Details**.
When a received waypoint banner appears, the dedicated Map key shows it; the
waypoint remains available from W while it has not expired.

**Go To** displays straight-line distance and initial true bearing from a valid
GPS fix. An outlined edge arrow points toward an offscreen waypoint. It does not
calculate road routes or turn instructions. Press **C** to follow GPS or **X**
to stop guidance.

Use **one regional IMG at a time**. Each build creates a file named `gmapsupp.img`.
Keep regional outputs in separate folders and back up any existing file on the card.

## Build

Download the [Montenegro PBF from Geofabrik](https://download.geofabrik.de/europe/montenegro/index.html)
and [mkgmap](https://www.mkgmap.org.uk/download/mkgmap.html).
Use Java 11 or later and Python 3 with osmium and Shapely 2 or later. From an empty
output directory run

```sh
sh /path/to/ELECROW-ThinkNode-M9/maps/build.sh montenegro.osm.pbf /path/to/mkgmap.jar montenegro
```

Choose `virpazar` or `podgorica` for a smaller file. Podgorica remains
the default if the third argument is omitted. The country profile uses a 2 GiB
Java heap limit. These profiles were tested with mkgmap r4924.
The extractor clips the Montenegro PBF, splits polygons at interior rings,
transliterates names to ASCII, and exports points from both individual nodes
and tagged areas. It keeps one road reference per way, preferring `ref` over
`int_ref`. The style writes it before the road name in the IMG label.
Retain the derived database and attribution with distributed maps.

The firmware build uses the checked-in world IMG. To regenerate it, use Java 11+
and Python with Shapely 2.1.2. Run `python3 world/generate.py` from this directory.
The generator verifies the pinned Natural Earth datasets and mkgmap download.
The overview omits streets and is intended for small-scale orientation.

## Reading the map

The Montenegro profile shows long water polygons with an estimated width of
12 m or less from Z15 when their oriented bounding box is at least five times
as long as it is wide. Large water bodies, seas and river lines retain their
usual zoom levels. At Z14 and below the profile also simplifies long, narrow
extensions of meadows, farmland, scrub, parks and forest. The full outlines
return at Z15. The generator prepares both levels before building the IMG.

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
projection approximates Mercator around the viewport center. The profiles omit building footprints.

The layers draw terrain, road outlines, street fills and major road fills in
separate passes across all intersecting subdivisions. This prevents a road end
cap from covering adjacent segments. The palette and north-up convention are
inspired by the [Garmin Quest 2 map page](https://static.garmin.com/pumac/FJCruiserQuest_ownersmanual.pdf#page=33).

Multi-map archives, NT/GMP, arbitrary TYP styles, routing and turn instructions
are outside this profile. The optional regional file is `/Garmin/gmapsupp.img` on microSD.
The built-in map at `/Garmin/gmapbmap.img` comes from the M9 LittleFS image.
The factory installer writes this image. App-only updates preserve the existing filesystem.

## Checks

From the `slint` directory, `sh checks/map-dynamic.sh /absolute/path/to/gmapsupp.img`
exercises dynamic overlays and map behavior on the host. The optional card-image
run of `sh checks/esp-emu.sh /absolute/path/to/card-fat.img` exercises the
ESP32-S3 test build with a read-only FAT image containing `/Garmin/gmapsupp.img`.
See the [firmware guide](../slint/README.md#checks) for prerequisites, frame
comparisons and the distinction between emulator and physical-device checks.

## Attribution

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright)
under the [Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
The filtered OSM databases are provided under the same license. The simulated
node markers are test fixtures and are not part of the OpenStreetMap data.
