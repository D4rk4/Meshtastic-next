# Meshtastic Next

Meshtastic Next is an independent fork of [Meshtastic firmware](https://github.com/meshtastic/firmware) for the **[Elecrow ThinkNode M9](https://meshtastic.org/docs/hardware/devices/elecrow/thinknode/)**. It pairs a keyboard-driven **FlipCTL UI** with **offline vector maps** in the classic Garmin IMG format. You can message a peer, check its signal and see its last reported position without a phone or an internet connection.

<p align="center">
  <img src="images/m9/thinknode-m9.png" width="760" alt="Two ThinkNode M9 mockups showing the FlipCTL home screen and an offline vector map of Virpazar near Lake Skadar">
</p>

_ThinkNode M9 mockups with 320 × 240 LCD captures from the ESP32-S3 running in esp-emu. The regional map uses OpenStreetMap data. Positions, network names and radio readings are simulated._

**[Download M9 firmware 2026.12.24.10](https://github.com/D4rk4/Meshtastic-next/releases/tag/2026.12.24.10)** · **[Open the illustrated user guide](manual/ThinkNode-M9-User-Guide.pdf)** · [Prepare a microSD map](variants/esp32s3/ELECROW-ThinkNode-M9/maps/README.md)

## What's new in 2026.12.24.10

- **MeshWork MW3.2** reuses blocks from previous replies, even after the M9 restarts. On a paired M9, a mounted microSD card enables the cache automatically. Without it, MeshWork uses MW3.1.
- **Read one exchange at a time.** Open a task and press **T** for Turns. Press **P** to pause a download and **Enter** to resume it. A busy gateway now shows a retry countdown.
- **Before updating**, [check the Mac adapter and card](#meshwork-on-the-m9). The cache stores readable fragments of conversations on microSD.

The [illustrated guide](manual/ThinkNode-M9-User-Guide.pdf) covers hardware controls on page 4, maps on pages 19-24, Wi-Fi on pages 34-39, MeshWork on pages 43-47 and installation on page 48. The linked reference index starts on page 52.

## Install or update

Download the **ThinkNode M9 ZIP** from the [release](https://github.com/D4rk4/Meshtastic-next/releases/tag/2026.12.24.10). Check the ZIP against `SHA256SUMS`, extract it into its own directory and keep the manifest, images and scripts together. Back up your identity keys before flashing. Connect the M9 with a USB data cable and identify its serial port.

| Your situation                                     | File and installer                                                  | Effect                                                                                                     |
| -------------------------------------------------- | ------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------- |
| Updating a working M9 on the same partition layout | `device-update.sh` or `device-update.bat` with the app `.bin`       | Keeps the existing filesystem, including any installed world map.                                          |
| First installation or recovery                     | `device-install.sh` or `device-install.bat` with the `.factory.bin` | **Erases flash**, including local settings, history and identity. Installs the bundled LittleFS world map. |

For a routine update on macOS or Linux, install `esptool` and run the following in the extracted directory. Replace the port and filename with your own. The build identifier in the filename differs from the release date.

```sh
bash device-update.sh -p SERIAL_PORT -f firmware-thinknode_m9-slint-BUILD.bin
```

For factory installation, follow the backup and installation instructions in the [user guide](manual/ThinkNode-M9-User-Guide.pdf). The factory script also needs `jq`. An app-only update cannot add a missing world map. Build the optional regional map separately.

## First field setup

1. Install the ThinkNode M9 firmware from [Releases](https://github.com/D4rk4/Meshtastic-next/releases). Choose the [installer](#install-or-update) that matches your current setup.
2. On the home screen press **R** to set the LoRa region. Restart after initial setup, review the modem preset and frequency slot, then enable transmission explicitly.
3. Open **Nodes** and select a peer. Press **U** for a fresh position or sensor request, favorites, contact management and invite trust. Press **B** in the node list to review ignored nodes.
4. Open **Settings** and press **Right** for device setup. Configure radio, Wi-Fi, MQTT, per-channel uplink and downlink, GPS, Smart Position, display, power and time on the M9.

## FlipCTL on the M9

The [FlipCTL](https://github.com/flipperdevices/flipctl-slint) interface runs on Slint and writes directly to the M9 display. The firmware keeps the black-and-orange UI in a 1-bit buffer and allocates a separate 16-color buffer only while a map is open. It sends changed parts of the screen over SPI.

|                                      Node details                                       |                                Channels                                 |                                    MeshWork demo                                    |
| :-------------------------------------------------------------------------------------: | :---------------------------------------------------------------------: | :---------------------------------------------------------------------------------: |
| ![Direct peer with RSSI history, SNR, distance and battery level](images/m9/detail.png) | ![Channel list showing default and custom keys](images/m9/channels.png) | ![MeshWork demo showing approvals, tasks and the gateway queue](images/m9/work.png) |

From **Nodes**, press **Right** to filter the list. Press **Enter** to inspect a peer, then **Enter** again to open a direct chat. In a conversation, hold **Enter** to read a long message one page at a time.

The chat editor reports the byte budget for the selected destination. The diacritic key switches between English and Russian input. Press **Right** on a preset to edit it. Each conversation tracks unread messages separately. Alert and detection packets can trigger a banner.

### Invite another M9

On both devices, open the other node and choose **U → Invite trust**. Compare the public key fingerprints on the two screens before accepting. Both devices must be in radio range of the same mesh and have compatible LoRa settings.

On the sender, select a private channel, press **Right**, then choose **Share via mesh**. Select the recipient and hold **Enter** to send. On the receiving M9, review the proposed secondary slot on the home screen and hold **Enter** to import. The sender receives confirmation after the other device saves the channel. The primary channel and radio settings stay unchanged.

The invite requires PKI and uses a separate application packet. Public and inherited keys are excluded. The QR option remains available for phones.

## MeshWork on the M9

MeshWork lets you start a task on a Mac gateway, read the result and reply from the keyboard. To try the controls locally, open **MeshWork** and press **D**. Press **D** again on the MeshWork home screen to leave the demo.

1. **Update the Mac radio adapter first.** Use a version that supports MW3.2 and select the `mw3.2` profile. A gateway set to `mw3.1` ignores requests carrying a cache identifier. The updated adapter also accepts MW3.1 requests.
2. **Check the gateway.** On an unpaired M9, open MeshWork and press **Enter**. Select the gateway node and compare all four lines of its public key with the Mac. Only if they match, press **Right** for **Connect**, then **Enter**.
3. **Open MeshWork → Link and queue.** Check the header and the **PSRAM / SD** row. The number in KiB shows memory used by whole replies. The word after the slash tells you whether the block cache is available.

| MW3.2 with a working card                                               | MW3.1 without the block cache                                       |
| ----------------------------------------------------------------------- | ------------------------------------------------------------------- |
| ![Link and queue showing MW3.2 and Ready](images/m9/meshwork-ready.png) | ![Link and queue showing MW3.1 and Off](images/m9/meshwork-off.png) |
| **Ready** lets the gateway refer to data already on the card.           | **Off** keeps whole replies in PSRAM for the current session.       |

**Ready** describes storage. Check **Go gateway** separately for a recent reply. To restore the cache, use **Settings → Right → Storage → Mount SD**, then reopen **Link and queue** from MeshWork home. See the [MeshWork controls and recovery steps](variants/esp32s3/ELECROW-ThinkNode-M9/slint/README.md#meshwork-and-the-microsd-cache).

**Card privacy.** The file `/meshwork-dre-v1.dat` contains unencrypted fragments of prompts and replies. Keep the card private. To avoid writing these fragments, start the M9 without a card or build with `M9_MW32=0`.

## Wi-Fi on a campus or at work

Use Wi-Fi when the M9 needs an IP connection, for example to reach an MQTT broker. Local LoRa messaging and offline maps work without Wi-Fi.

| Scan nearby networks                                             | Set up PEAP                                 | Choose a TTLS inner method                  |
| ---------------------------------------------------------------- | ------------------------------------------- | ------------------------------------------- |
| ![Detected networks and security types](images/m9/wifi-scan.png) | ![M9 PEAP profile](images/m9/wifi-peap.png) | ![M9 TTLS profile](images/m9/wifi-ttls.png) |

1. From **Settings**, press **Right** and open **Wi-Fi and MQTT → Wi-Fi settings → Scan networks**. The M9 distinguishes open, personal and 802.1X networks. A scan cannot tell which EAP method your organization uses.
2. For **WPA2 Enterprise**, choose **PEAP** with MSCHAPv2 or **TTLS** with MSCHAPv2, PAP, CHAP or MSCHAP. Enter the username, password and optional outer identity supplied by your administrator.
3. Check the device clock and enter the authentication server's DNS name. Use the built-in trust store or import the administrator's CA certificate from `/wifi-ca.pem` on microSD. Keep **Ignore server certificate** off. Enabling it removes the server identity check and can expose credentials.
4. Choose **Apply**, review the changes and hold the center control to confirm. Check that Wi-Fi is enabled. After the restart, open **Connection status** and check the assigned address, gateway and DNS.

The M9 stores one station profile. If your network is labeled “WPA/WPA2 Enterprise”, it must accept WPA2. See the [Wi-Fi guide](variants/esp32s3/ELECROW-ThinkNode-M9/slint/README.md#wi-fi-and-enterprise-networks) for certificate handling and troubleshooting.

## Rendering performance

Median time per update in **esp-emu 1.6.0** on an emulated ESP32-S3 with 8 MiB PSRAM. Each row uses five warmups and 50 measured updates. A full redraw writes all 153,600 bytes to a 320 × 240 RGB565 memory display.

| Operation                 | FlipCTL-Slint | Stock MUI | Less time with FlipCTL |
| ------------------------- | ------------: | --------: | ---------------------: |
| Home, full redraw         |       8.86 ms |  11.38 ms |                    22% |
| Nodes, full redraw        |      12.37 ms |  13.05 ms |                     5% |
| Settings, full redraw     |       8.47 ms |  10.44 ms |                    19% |
| Move the selection        |       6.89 ms |   8.36 ms |                    18% |
| Update one RSSI reading   |       2.09 ms |   4.48 ms |                    53% |
| Scroll a list of 70 nodes |       7.07 ms |  17.65 ms |                    60% |

The [M9 benchmark](variants/esp32s3/ELECROW-ThinkNode-M9/slint/checks/esp-bench.inc) includes controller updates, rendering, pixel packing and LCD expansion. The comparison uses the [stock device-ui components](https://github.com/meshtastic/device-ui/tree/fb3c069926505c1d59a9ab7b547edfda9f82e70e) with LVGL 9.6.0. Layouts and controller paths differ. Physical SPI transfers and panel latency are outside this measurement.

The monochrome UI keeps its 9,600-byte framebuffer. It now composites a full line in 320 bytes before packing it into one bit per pixel. The map retains its 16-color palette.

## Offline maps

**Press Map to open the built-in world map without a microSD card.** The M9 LittleFS image includes `/Garmin/gmapbmap.img` with land, seas, lakes, rivers, country borders and cities from [Natural Earth](https://www.naturalearthdata.com/).

For street detail, [build a Montenegro IMG](variants/esp32s3/ELECROW-ThinkNode-M9/maps/README.md) or use another compatible Garmin IMG. Copy the file to `/Garmin/gmapsupp.img` at the root of the microSD card. When the scale bar reads **20 km** or less, the M9 automatically draws regional detail wherever it overlaps the screen. The world map remains visible beyond the regional file’s bounds. Both maps are vector-only. Legacy PNG tiles and raster PMTiles archives are no longer supported.

|                               Node positions                                |                              Virpazar and Lake Skadar                               |                                   Virpazar town center                                   |
| :-------------------------------------------------------------------------: | :---------------------------------------------------------------------------------: | :--------------------------------------------------------------------------------------: |
| ![Node map showing nearby peers and the selected node](images/m9/atlas.png) | ![Lake Skadar, wetlands and numbered highways at zoom 12](images/m9/virpazar12.png) | ![Local streets and points of interest in Virpazar at zoom 16](images/m9/virpazar16.png) |

- Press **M** on the home screen to plot nodes that have shared their coordinates. Press **N** to cycle through peers and **D** to open the selected peer’s details.
- **Follow GPS** keeps your position centered. Pan with the arrow keys to pause tracking, then press **C** to resume. **+** and **−** change zoom without changing the tracking mode. Press **T** or **Map** to switch views.

Press **L** on either map to open the legend. It covers 20 types of points of interest and 10 terrain categories. Around Virpazar, look for reeds and blue strokes marking wetlands. In town, a bed marks lodging and a tent marks a campsite.

On the vector map, street names follow the roads and route numbers appear in boxes. While you move, the header can show a nearby road that matches your course. The match is approximate and never moves your GPS position.

| Map legend                                       | Built-in overview                                                         | Regional detail                                                      |
| ------------------------------------------------ | ------------------------------------------------------------------------- | -------------------------------------------------------------------- |
| ![Map symbols and terrain](images/m9/legend.png) | ![Adriatic coast on the LittleFS world map](images/m9/world-adriatic.png) | ![Streets and river crossings in Podgorica](images/m9/podgorica.png) |

### Mark and share a waypoint

Pan the map until the crosshair is over the target. Hold **Enter** to mark it. Enter a name, add an optional description, select an icon and choose an expiry. Open **Save or send** and choose local storage, a channel, or a direct recipient. Hold **Enter** to confirm. A local save sends no radio packet. Channel recipients can see the exact coordinates. A direct send requires PKI.

|                           Mark a location                            |                               Inspect a waypoint                               |                      Follow a bearing                       |
| :------------------------------------------------------------------: | :----------------------------------------------------------------------------: | :---------------------------------------------------------: |
| ![Name, icon and expiry for Riverside](images/m9/waypoint-mark.webp) | ![Waypoint card with range, bearing and actions](images/m9/waypoint-card.webp) | ![Go To on the Virpazar map](images/m9/waypoint-guide.webp) |

- Press **Map** when a waypoint banner appears. Later, press **W** on either map, select a point, and press **Enter** to center it or **Right** to open its card.
- Press **D** on a selected point for details, forwarding or local deletion. Forwarding sends a new copy with the original expiry. Local deletion leaves other users’ copies intact.
- **Go To** shows straight-line distance and true bearing from a GPS fix. An edge arrow indicates an offscreen target. Press **C** to resume GPS follow or **X** to stop guidance. The bearing does not account for terrain, barriers or roads.

[Watch the waypoint workflow in the emulator](images/m9/waypoints.gif). The M9 uses the standard Meshtastic `WAYPOINT_APP` packet format.

### Moving nodes

Both maps keep north at the top. The white **N** arrow stays fixed in the upper left. The black M9 arrow turns with your GPS course over ground. Green triangles show the direction of moving peers. A dot marks a stopped node or one without a reliable course.

On the vector map, press **N** to cycle through visible peers. The selected peer turns magenta and its course and speed appear in the header when available. A **~** marks an estimate from two recent positions. Press **M** to return to your own readings without moving the map.

|                                        Virpazar · M-2 and R-15                                         |                                          Podgorica · Morača crossings                                          |
| :----------------------------------------------------------------------------------------------------: | :------------------------------------------------------------------------------------------------------------: |
| ![M9 following M-2 past the wetlands as two peers move through Virpazar](images/m9/virpazar-fleet.gif) | ![M9 crossing Millennium Bridge while a selected peer stops and resumes moving](images/m9/podgorica-fleet.gif) |

_Both emulator replays show three minutes of simulated GPS reports at 12.5× speed. On a real mesh, markers stay at the last reported position until a new fix arrives._

### Garmin IMG compatibility

The [Montenegro map guide](variants/esp32s3/ELECROW-ThinkNode-M9/maps/README.md) shows how to turn an OpenStreetMap extract into a Garmin-compatible vector map with [mkgmap](https://www.mkgmap.org.uk/) and the included style. The M9 renders roads, waterways, land cover, place names and selected points of interest from the file.

Each source must contain a **single classic, unencrypted IMG map** with contiguous TRE, RGN and LBL sections and 8-bit labels. The M9 does not support NT/GMP maps, multi-map archives, custom TYP styles or turn-by-turn routing.

Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), licensed under [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/). Both examples use the [Geofabrik Montenegro extract](https://download.geofabrik.de/europe/montenegro/index.html).

## Storage and recovery

**Settings → Right → Storage** reports the state of the chat journal on LittleFS separately from microSD. Save or restore the display and banner profile at `/m9-ui.bin` on microSD. This file excludes identity keys, radio settings, PINs and network credentials. Identity backup is a separate operation. Protect the card because the identity backup is unencrypted.

## Build for ThinkNode M9

The [firmware workflow](https://github.com/D4rk4/Meshtastic-next/actions/workflows/m9-release.yml) builds only `thinknode_m9-slint`. Pushing a new tag publishes the firmware to [GitHub Releases](https://github.com/D4rk4/Meshtastic-next/releases). A manual run produces a downloadable build artifact without creating a release.

The ZIP includes the update and factory images, LittleFS, OTA, the device manifest and installation scripts. The factory installer writes the world map to LittleFS. An app-only update preserves the existing filesystem, so it cannot add the map to older installations. For optional regional detail, use the [map guide](variants/esp32s3/ELECROW-ThinkNode-M9/maps/README.md).

Install [PlatformIO](https://platformio.org/) and the [Espressif Rust toolchain](https://github.com/esp-rs/espup). Load the environment generated by `espup`, then run the following commands.

```sh
git clone --recurse-submodules https://github.com/D4rk4/Meshtastic-next.git
cd Meshtastic-next
pio run -e thinknode_m9-slint
```

The build produces firmware in `.pio/build/thinknode_m9-slint/`. The M9 can configure its own region and radio. The [M9 firmware guide](variants/esp32s3/ELECROW-ThinkNode-M9/slint/README.md) covers the keyboard controls, memory layout, alternate build targets and host simulator.

**Verification.** Host tests cover MW3, MW3.1 and MW3.2. The ESP32-S3 emulator exercised all 31 UI pages, pairing, locking, map fallback and 300 simulated GPS fixes. It also tested cache recovery after a restart, damaged records and a busy SPI bus. The screenshots come from esp-emu. The animated routes use the host simulator.

**Physical hardware.** This release still needs an M9 check of LoRa and BLE, display timing, card removal and power loss during a write.

## Credits and license

This fork builds on [Meshtastic](https://meshtastic.org/) and [Flipper Devices’ FlipCTL](https://github.com/flipperdevices/flipctl-slint). See the [firmware license](LICENSE) and [UI and font credits](variants/esp32s3/ELECROW-ThinkNode-M9/slint/README.md#sources).
