"""Build the display-only no_std library with the Espressif Rust toolchain."""

import os
from pathlib import Path
import shutil
import subprocess

Import("env")

if not env.IsCleanTarget() and not env.IsIntegrationDump():
    crate = Path(env.subst("$PROJECT_DIR")) / "variants/esp32s3/ELECROW-ThinkNode-M9/slint"
    target = "xtensa-esp32s3-none-elf"
    out = Path(env.subst("$BUILD_DIR")).resolve() / "cargo"
    cargo = shutil.which("cargo")
    if not cargo:
        raise RuntimeError("M9 Slint needs cargo and the esp toolchain. See slint/README.md")
    subprocess.run(
        [cargo, "+esp", "build", "--locked", "--release", "--target", target, "-Zbuild-std=core,alloc",
         "--target-dir", str(out)],
        cwd=crate, env={**os.environ, "CARGO_PROFILE_RELEASE_PANIC": "abort"}, check=True,
    )
    env.Append(LIBPATH=[str(out / target / "release")], LIBS=["m9_slint"])
