# Meshtastic Next

Meshtastic Next is an independent fork of [Meshtastic firmware](https://github.com/meshtastic/firmware) for the **[Elecrow ThinkNode M9](https://meshtastic.org/docs/hardware/devices/elecrow/thinknode/)**. It pairs a keyboard-driven **FlipCTL UI** with **offline vector maps** in the classic Garmin IMG format. You can message a peer, check its signal and see its last reported position without a phone or an internet connection.

<p align="center">
  <img src="images/m9/thinknode-m9.png" width="760" alt="Two ThinkNode M9 mockups showing the FlipCTL home screen and an offline vector map of Virpazar near Lake Skadar">
</p>

*ThinkNode M9 mockups with 320 × 240 emulator captures. The map uses real OpenStreetMap data. Node positions and radio readings are simulated.*

## FlipCTL on the M9

The [FlipCTL](https://github.com/flipperdevices/flipctl-slint) interface runs on Slint and writes directly to the M9 display. The firmware keeps the black-and-orange UI in a 1-bit buffer and allocates a separate 16-color buffer only while a map is open. It sends changed parts of the screen over SPI.

| Node details | Channels | MeshWork demo |
| :---: | :---: | :---: |
| ![Peer distance, hop count, RSSI, SNR and battery level](images/m9/detail.png) | ![Channel list showing default and custom keys](images/m9/channels.png) | ![MeshWork demo showing approvals, tasks and projects](images/m9/work.png) |

From **Nodes**, press **Right** to filter the list. Press **Enter** to inspect a peer, then **Enter** again to open a direct chat. In a conversation, hold **Enter** to read a long message one page at a time.

## Offline maps

**Press Map to open the built-in world map without a microSD card.** The M9 LittleFS image includes `/Garmin/gmapbmap.img` with land, seas, lakes, rivers, country borders and cities from [Natural Earth](https://www.naturalearthdata.com/).

For street detail, [build a Montenegro IMG](variants/esp32s3/ELECROW-ThinkNode-M9/maps/README.md) or use another compatible Garmin IMG. Copy the file to `/Garmin/gmapsupp.img` at the root of the microSD card. When the scale bar reads **20 km** or less, the M9 automatically draws regional detail wherever it overlaps the screen. The world map remains visible beyond the regional file’s bounds. Both maps are vector-only. Legacy PNG tiles and raster PMTiles archives are no longer supported.

| Node positions | Virpazar and Lake Skadar | Virpazar town center |
| :---: | :---: | :---: |
| ![Node map showing nearby peers and the selected node](images/m9/atlas.png) | ![Lake Skadar, wetlands and numbered highways at zoom 12](images/m9/virpazar12.png) | ![Drinking water and lodging in Virpazar at zoom 16](images/m9/virpazar16.png) |

- Press **M** on the home screen to plot nodes that have shared their coordinates. Press **N** to cycle through peers and **D** to open the selected peer’s details.
- **Follow GPS** keeps your position centered. Pan with the arrow keys to pause tracking, then press **C** to resume. **+** and **−** change zoom without changing the tracking mode. Press **T** or **Map** to switch views.

Press **L** on either map to open the legend. It covers 20 types of points of interest and 10 terrain categories. Around Virpazar, look for reeds and blue strokes marking wetlands. In town, a bed marks lodging and a tent marks a campsite.

On the vector map, street names follow the roads and route numbers appear in boxes. While you move, the header can show a nearby road that matches your course. The match is approximate and never moves your GPS position.

| Map legend | Podgorica | Morača riverfront |
| :---: | :---: | :---: |
| ![Symbols for 20 point categories and ten types of terrain](images/m9/legend.png) | ![Podgorica road network and rivers](images/m9/podgorica12.png) | ![Streets and places along the Morača](images/m9/podgorica15.png) |

### Moving nodes

Both maps keep north at the top. The white **N** arrow stays fixed in the upper left. The black M9 arrow turns with your GPS course over ground. Green triangles show the direction of moving peers. A dot marks a stopped node or one without a reliable course.

On the vector map, press **N** to cycle through visible peers. The selected peer turns magenta and its course and speed appear in the header when available. A **~** marks an estimate from two recent positions. Press **M** to return to your own readings without moving the map.

| Virpazar · M-2 and R-15 | Podgorica · Morača crossings |
| :---: | :---: |
| ![M9 following M-2 past the wetlands as two peers move through Virpazar](images/m9/virpazar-fleet.gif) | ![M9 crossing Millennium Bridge while a selected peer stops and resumes moving](images/m9/podgorica-fleet.gif) |

*Both emulator replays show three minutes of simulated GPS reports at 12.5× speed. On a real mesh, markers stay at the last reported position until a new fix arrives.*

### Garmin IMG compatibility

The [Montenegro map guide](variants/esp32s3/ELECROW-ThinkNode-M9/maps/README.md) shows how to turn an OpenStreetMap extract into a Garmin-compatible vector map with [mkgmap](https://www.mkgmap.org.uk/) and the included style. The M9 renders roads, waterways, land cover, place names and selected points of interest from the file.

Each source must contain a **single classic, unencrypted IMG map** with contiguous TRE, RGN and LBL sections and 8-bit labels. The M9 does not support NT/GMP maps, multi-map archives, custom TYP styles or turn-by-turn routing.

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), licensed under [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/). Both examples use the [Geofabrik Montenegro extract](https://download.geofabrik.de/europe/montenegro/index.html).

## Build for ThinkNode M9

The [firmware workflow](https://github.com/D4rk4/Meshtastic-next/actions/workflows/m9-release.yml) builds only `thinknode_m9-slint`. Pushing a new tag publishes the firmware to [GitHub Releases](https://github.com/D4rk4/Meshtastic-next/releases). A manual run produces a downloadable build artifact without creating a release.

The ZIP includes the update and factory images, LittleFS, OTA, the device manifest and installation scripts. The factory installer writes the world map to LittleFS. An app-only update preserves the existing filesystem, so it cannot add the map to older installations. For optional regional detail, use the [map guide](variants/esp32s3/ELECROW-ThinkNode-M9/maps/README.md).

Install [PlatformIO](https://platformio.org/) and the [Espressif Rust toolchain](https://github.com/esp-rs/espup). Load the environment generated by `espup`, then run the following commands.

```sh
git clone --recurse-submodules https://github.com/D4rk4/Meshtastic-next.git
cd Meshtastic-next
pio run -e thinknode_m9-slint
```

The build produces firmware in `.pio/build/thinknode_m9-slint/`. Use a Meshtastic client to set your region and radio configuration. The [M9 firmware guide](variants/esp32s3/ELECROW-ThinkNode-M9/slint/README.md) covers the keyboard controls, memory layout, alternate build targets and host simulator.

**Hardware status.** The firmware builds for ESP32-S3 and the UI has been tested in the host simulator. Display behavior, radio traffic and microSD performance still need verification on a physical M9.

## Credits and license

This fork builds on [Meshtastic](https://meshtastic.org/) and [Flipper Devices’ FlipCTL](https://github.com/flipperdevices/flipctl-slint). See the [firmware license](LICENSE) and [UI and font credits](variants/esp32s3/ELECROW-ThinkNode-M9/slint/README.md#sources).
