#!/usr/bin/env python3
"""Build the firmware and publish it for the web page's Flash panel.

  python tools/make_release.py            build with PlatformIO, then write web/firmware/
  python tools/make_release.py --no-build reuse the last build

Writes web/firmware/actua_c6-<version>.bin (one image to flash at address 0: bootloader, partition table,
boot_app0 and the application merged) and updates web/firmware/manifest.json, which the page reads.
Needs PlatformIO (it provides esptool). The version is read from FW_VERSION in src/app/main.cpp.
"""
import argparse
import datetime
import glob
import hashlib
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENV = "actua_c6"
BUILD = os.path.join(ROOT, ".pio", "build", ENV)
OUT = os.path.join(ROOT, "web", "firmware")
PIO_HOME = os.path.join(os.path.expanduser("~"), ".platformio", "packages")


def find(pattern):
    hits = sorted(glob.glob(os.path.join(PIO_HOME, pattern)))
    if not hits:
        sys.exit(f"cannot find {pattern} under {PIO_HOME}; build once with PlatformIO first")
    return hits[-1]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--notes", default="", help="one line shown next to the release in the page")
    a = ap.parse_args()

    version = re.search(r'FW_VERSION\s*=\s*"([^"]+)"', open(os.path.join(ROOT, "src", "app", "main.cpp"), encoding="utf8").read()).group(1)
    if not a.no_build:
        subprocess.check_call(["pio", "run", "-e", ENV], cwd=ROOT)
    parts = [("0x0", os.path.join(BUILD, "bootloader.bin")), ("0x8000", os.path.join(BUILD, "partitions.bin")),
             ("0xe000", os.path.join(find("framework-arduinoespressif32"), "tools", "partitions", "boot_app0.bin")),
             ("0x10000", os.path.join(BUILD, "firmware.bin"))]
    for _, f in parts:
        if not os.path.exists(f):
            sys.exit(f"missing {f}: run without --no-build")
    os.makedirs(OUT, exist_ok=True)
    name = f"actua_c6-{version}.bin"
    image = os.path.join(OUT, name)
    esptool = os.path.join(find("tool-esptoolpy*"), "esptool.py")
    cmd = [sys.executable, esptool, "--chip", "esp32c6", "merge_bin", "-o", image, "--flash_mode", "dio", "--flash_freq", "80m",
           "--flash_size", "4MB"] + [x for off, f in parts for x in (off, f)]
    subprocess.check_call(cmd)
    data = open(image, "rb").read()
    entry = {"id": f"c6-{version}", "name": f"Actua {version} (ESP32-C6)", "version": version, "chip": "esp32c6", "file": name,
             "size": len(data), "sha256": hashlib.sha256(data).hexdigest(), "built": datetime.date.today().isoformat(),
             "notes": a.notes}
    mpath = os.path.join(OUT, "manifest.json")
    m = json.load(open(mpath)) if os.path.exists(mpath) else {"releases": []}
    m["releases"] = [r for r in m["releases"] if r["id"] != entry["id"]] + [entry]
    m["releases"].sort(key=lambda r: [int(x) if x.isdigit() else x for x in re.split(r"[.-]", r["version"])], reverse=True)
    json.dump(m, open(mpath, "w"), indent=2)
    print(f"wrote {image} ({len(data)} bytes) and {mpath}")


if __name__ == "__main__":
    main()
