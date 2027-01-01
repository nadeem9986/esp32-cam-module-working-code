#!/usr/bin/env python3
"""Fail if the camera sketch does not serve the endpoints the rover UI calls.

The rover controller page runs on the rover's own access point and calls the camera by URL, so
a route that exists on one side and not the other is a dead button with no error anywhere. This
check reads the routes the sketch registers and the URLs the rover UI fetches, and exits 1 when
the sketch cannot answer one of them, or when its responses carry no CORS header (a browser
drops a cross-origin response without one, even when the request succeeded).

  python3 tools/check_cam_routes.py                      # bundled contract, this repo's sketch
  python3 tools/check_cam_routes.py --ui ../esp32-rover/rover-controller/include/web_ui.h
"""
import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_SKETCH = os.path.join(os.path.dirname(HERE), "esp32camhotspotcamera.ino")

# What the rover UI calls today, kept here so the check works without the other repo checked out.
# --ui re-derives this list from web_ui.h instead.
DEFAULT_CONTRACT = [("GET", "/led"), ("GET", "/capture")]


def routes_from_sketch(path):
    text = open(path, encoding="utf-8", errors="replace").read()
    found = set()
    for route, method in re.findall(r'server\.on\(\s*"([^"]+)"\s*,\s*(HTTP_\w+)', text):
        found.add((method.replace("HTTP_", ""), route))
    for route in re.findall(r'\.uri\s*=\s*"([^"]+)"', text):
        found.add(("GET", route))
    return found, text


def contract_from_ui(path):
    text = open(path, encoding="utf-8", errors="replace").read()
    calls = set()
    for target in re.findall(r'\$\{getCamBaseUrl\(\)\}(/[^\s`\'"]*)', text):
        route = target.split("?")[0]
        calls.add(("GET", route))
    return sorted(calls)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sketch", default=DEFAULT_SKETCH)
    ap.add_argument("--ui", help="web_ui.h from the rover controller, to derive the contract from")
    args = ap.parse_args()

    contract = contract_from_ui(args.ui) if args.ui else DEFAULT_CONTRACT
    routes, text = routes_from_sketch(args.sketch)
    has_cors = "Access-Control-Allow-Origin" in text

    print(f"contract: " + ", ".join(f"{m} {r}" for m, r in contract))
    print(f"sketch routes: " + ", ".join(sorted(f"{m} {r}" for m, r in routes)))

    missing = [(m, r) for m, r in contract if (m, r) not in routes]
    problems = []
    if missing:
        problems.append("no route for " + ", ".join(f"{m} {r}" for m, r in missing))
    if not has_cors:
        problems.append("no Access-Control-Allow-Origin header, so a cross-origin fetch is dropped by the browser")

    if problems:
        for p in problems:
            print("FAIL - " + p)
        return 1
    print("OK - every endpoint the rover UI calls exists and the responses allow cross-origin reads")
    return 0


if __name__ == "__main__":
    sys.exit(main())
