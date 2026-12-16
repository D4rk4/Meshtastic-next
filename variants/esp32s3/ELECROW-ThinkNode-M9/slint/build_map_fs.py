"""Add the M9 overview map to this environment's LittleFS image."""

# trunk-ignore-all(ruff/F821)
# trunk-ignore-all(flake8/F821): For SConstruct imports
from pathlib import Path
import shutil

Import("env")

if not env.IsCleanTarget() and not env.IsIntegrationDump():
    data = Path(env.subst("$PROJECT_DATA_DIR"))
    staging = Path(env.subst("$BUILD_DIR")) / "m9-fs"
    world = Path(env.subst("$PROJECT_DIR")) / "variants/esp32s3/ELECROW-ThinkNode-M9/maps/world/gmapbmap.img"
    image = env.File(env.subst("$BUILD_DIR/${ESP32_FS_IMAGE_NAME}.bin"))

    # Stage before SCons scans the data directory, including incremental builds.
    if not world.is_file() or world.stat().st_size == 0:
        raise RuntimeError(f"Missing M9 overview map: {world}")
    if staging.exists():
        shutil.rmtree(staging)
    shutil.copytree(data, staging)
    (staging / "Garmin").mkdir(exist_ok=True)
    shutil.copyfile(world, staging / "Garmin/gmapbmap.img")

    env.Replace(PROJECT_DATA_DIR=str(staging))
    env.AlwaysBuild(image)
