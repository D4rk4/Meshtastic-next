"""Package the selected M9 build, checking the manifest before publishing."""

import argparse
import hashlib
import json
import shutil
import zipfile
from pathlib import Path

from littlefs import LittleFS, UserContext

TARGET = "thinknode_m9-slint"
OTA = "mt-esp32s3-ota.bin"
OTA_SHA256 = "3e62c5451afda604bac372444f058fc689dd588a87772ad4be90c228e04c1995"


def digest(path, algorithm="sha256"):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, algorithm).hexdigest()


def verify_world(image):
    data = bytearray(image.read_bytes())
    fs = LittleFS(context=UserContext(buffer=data), block_size=4096, block_count=len(data) // 4096,
                  read_size=256, prog_size=256, name_max=64, mount=False)
    fs.mount()
    try:
        world = Path("variants/esp32s3/ELECROW-ThinkNode-M9/maps/world/gmapbmap.img")
        with fs.open("/Garmin/gmapbmap.img", "rb") as embedded:
            if embedded.read() != world.read_bytes():
                raise ValueError("LittleFS world map does not match the M9 source")
    finally:
        fs.unmount()


def package(version, ota, output):
    build = Path(".pio/build") / TARGET
    base = f"firmware-{TARGET}-{version}"
    metadata = build / f"{base}.mt.json"
    manifest = json.loads(metadata.read_text())
    if (manifest["version"], manifest["platformioTarget"], manifest["mcu"]) != (
        version, TARGET, "esp32s3"
    ):
        raise ValueError("Unexpected M9 build metadata")
    if digest(ota) != OTA_SHA256:
        raise ValueError("Unexpected ESP32-S3 OTA image")

    files = {f["name"]: f for f in manifest["files"]}
    images = [f"{base}.bin", f"{base}.factory.bin", f"littlefs-{TARGET}-{version}.bin"]
    for name in images:
        path = build / name
        info = files[name]
        if (not info["bytes"] or path.stat().st_size != info["bytes"]
                or digest(path, "md5") != info["md5"]):
            raise ValueError(f"Bad firmware file: {name}")

    verify_world(build / f"littlefs-{TARGET}-{version}.bin")
    output.mkdir(parents=True, exist_ok=False)
    for name in images:
        shutil.copyfile(build / name, output / name)
    shutil.copyfile(ota, output / OTA)
    manifest["files"] = [files[name] for name in images] + [
        {"name": OTA, "part_name": "app1", "bytes": ota.stat().st_size, "md5": digest(ota, "md5")}
    ]
    (output / metadata.name).write_text(json.dumps(manifest, indent=2) + "\n")

    assets = sorted(output.iterdir())
    bundle = output / f"{base}.zip"
    with zipfile.ZipFile(bundle, "w", zipfile.ZIP_DEFLATED) as archive:
        for path in assets:
            archive.write(path, path.name)
        for action in ("install", "update"):
            for ext in ("sh", "bat"):
                script = Path("bin") / f"device-{action}.{ext}"
                archive.write(script, script.name)
    (output / "SHA256SUMS").write_text(
        "".join(f"{digest(path)}  {path.name}\n" for path in [*assets, bundle])
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version")
    parser.add_argument("ota", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    package(args.version, args.ota, args.output)
