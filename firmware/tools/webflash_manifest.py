"""Collect a finished build for the web flasher on the website.

ESP Web Tools (<esp-web-install-button>, see wiki/pages/flasher.md) reads a
manifest that lists the files and their flash offsets.  This script takes both
from what ``idf.py build`` produced, so nothing is written down twice:

* the files and offsets come from ``build/flasher_args.json``,
* the version comes from ``FD_VERSION`` in ``main/version.h``.

Two manifests are written, each with its own install button:

``manifest.json``
    the complete install, the same files at the same offsets as
    ``idf.py flash``.  For a new board and when something is broken.
``manifest-update.json``
    only the app.  The NVS partition with the WiFi and display settings
    stays as it is.  Only use it when bootloader and partition table did
    not change between the two versions.

Run it after ``idf.py build``::

    python tools/webflash_manifest.py build OUT

The result goes to ``firmware/<version>/`` on the website (CI does that), a
copy to ``firmware/latest/``.  For a local ``mkdocs serve`` pass
``../wiki/static/firmware/latest`` as OUT.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import sys
from pathlib import Path

NAME = "flipdot-brose"

# flasher_args.json key, file name in the output folder, offset in
# manifest-update.json (None: not part of an update)
PARTS = [
    ("bootloader", "bootloader.bin", False),
    ("partition-table", "partition-table.bin", False),
    ("app", "flipdot.bin", True),
]


def version(main_dir: Path) -> str:
    text = (main_dir / "version.h").read_text(encoding="utf-8")
    match = re.search(r'#define\s+FD_VERSION\s+"([^"]+)"', text)
    if not match:
        sys.exit(f"FD_VERSION not found in {main_dir / 'version.h'}")
    return match[1]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("build", type=Path, help="the build folder of idf.py")
    parser.add_argument("out", type=Path, help="folder to fill")
    args = parser.parse_args()
    build, out = args.build.resolve(), args.out.resolve()

    flasher_args = json.loads((build / "flasher_args.json").read_text())
    if flasher_args.get("extra_esptool_args", {}).get("chip") != "esp32":
        sys.exit("this board's web flasher knows the ESP32 only")

    fd_version = version(Path(__file__).resolve().parent.parent / "main")
    out.mkdir(parents=True, exist_ok=True)

    parts = []
    for key, name, _ in PARTS:
        entry = flasher_args[key]
        shutil.copyfile(build / entry["file"], out / name)
        parts.append({"path": name, "offset": int(entry["offset"], 16)})

    # blank otadata (all 0xFF) boots the factory partition, like idf.py flash
    manifest = {
        "name": NAME,
        "version": fd_version,
        "new_install_prompt_erase": True,
        "builds": [{"chipFamily": "ESP32", "parts": parts}],
    }
    update = {
        "name": NAME,
        "version": fd_version,
        "builds": [
            {
                "chipFamily": "ESP32",
                "parts": [
                    {"path": name, "offset": int(flasher_args[key]["offset"], 16)}
                    for key, name, in_update in PARTS
                    if in_update
                ],
            }
        ],
    }
    for file, data in (("manifest.json", manifest), ("manifest-update.json", update)):
        (out / file).write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")

    print(f"{NAME} {fd_version}: {', '.join(p['path'] for p in parts)} -> {out}")


if __name__ == "__main__":
    main()
