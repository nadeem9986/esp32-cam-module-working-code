#!/usr/bin/env python3
"""Fail if the sketch leaves any camera_config_t field unset.

camera_config_t is a plain C struct, so every field the sketch does not assign keeps whatever
was on the stack. The driver reads more fields than a typical sketch sets (fb_location,
grab_mode, sccb_i2c_port, jpeg_buffer_size), which is how a camera can fail to start or
allocate its frame buffer in the wrong memory.

  python3 tools/check_camera_config.py                       # check the sketch in this repo
  python3 tools/check_camera_config.py --header /path/esp_camera.h   # re-derive the field list

Exit code 0 when every field is set, 1 when something is missing.
"""
import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_SKETCH = os.path.join(os.path.dirname(HERE), "esp32camhotspotcamera.ino")

# Mirrors camera_config_t in esp32-camera's driver/include/esp_camera.h (v2.x).
# conv_mode is only present when CONFIG_CAMERA_CONVERTER_ENABLED is set, so it is not required.
FIELDS = [
    "pin_pwdn", "pin_reset", "pin_xclk", "pin_sccb_sda", "pin_sccb_scl",
    "pin_d7", "pin_d6", "pin_d5", "pin_d4", "pin_d3", "pin_d2", "pin_d1", "pin_d0",
    "pin_vsync", "pin_href", "pin_pclk",
    "xclk_freq_hz", "ledc_timer", "ledc_channel",
    "pixel_format", "frame_size", "jpeg_quality", "fb_count",
    "fb_location", "grab_mode", "sccb_i2c_port", "jpeg_buffer_size",
]

# The sketch may use the legacy names for the two SCCB pins; both map to the same union member.
ALIASES = {"pin_sscb_sda": "pin_sccb_sda", "pin_sscb_scl": "pin_sccb_scl"}


def fields_from_header(path):
    text = open(path, encoding="utf-8", errors="replace").read()
    match = re.search(r"\}\s*camera_config_t\s*;", text, re.S)
    if not match:
        raise SystemExit(f"could not find camera_config_t in {path}")
    start = text.rfind("typedef struct", 0, match.start())
    if start == -1:
        raise SystemExit(f"could not find the camera_config_t struct body in {path}")
    body = text[text.index("{", start) + 1:match.start()]
    if not match:
        raise SystemExit(f"could not find camera_config_t in {path}")
    found = []
    for line in body.splitlines():
        line = line.split("/*!<")[0]
        name = re.search(r"([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*;", line)
        if name and name.group(1) not in found:
            found.append(name.group(1))
    return [f for f in found if f != "conv_mode"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sketch", default=DEFAULT_SKETCH)
    ap.add_argument("--header", help="esp_camera.h to derive the field list from")
    args = ap.parse_args()

    fields = fields_from_header(args.header) if args.header else FIELDS
    sketch = open(args.sketch, encoding="utf-8", errors="replace").read()
    assigned = set(re.findall(r"config\.(\w+)\s*=", sketch))
    assigned |= {ALIASES[a] for a in assigned if a in ALIASES}

    missing = [f for f in fields if f not in assigned]
    print(f"{os.path.basename(args.sketch)}: {len(assigned & set(fields))}/{len(fields)} camera_config_t fields set")
    if missing:
        print("missing: " + ", ".join(missing))
        print("Every field must be set: the struct is not zeroed by the driver.")
        return 1
    print("all fields set")
    return 0


if __name__ == "__main__":
    sys.exit(main())
