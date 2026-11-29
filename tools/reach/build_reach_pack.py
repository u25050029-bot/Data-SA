#!/usr/bin/env python3
"""Reach routing data for the desktop app, from the website's reach tiles (grid-of-sa/reach/tiles).

Usage: python3 build_reach_pack.py REACH_TILES_DIR OUT_DIR
Writes into OUT_DIR (the app's packs folder):
  reach.pmtiles        every z10 routing tile at z10/x/y and the national major-road graph at z0/0/0, each the
                       website's gzipped binary tile (the back-end serves it gzip-encoded, the app inflates it)
  reach-transit.json   the public transport route patterns (website transit.js)
Roads, routes and stops: OpenStreetMap contributors (ODbL); see reach/README.md for the other sources.
"""
import base64
import json
import os
import sys

from pmtiles.tile import Compression, TileType, zxy_to_tileid
from pmtiles.writer import Writer


def text(path):
    t = open(path, encoding="utf-8").read().strip()
    v = json.loads(t)
    return json.loads(v) if isinstance(v, str) and v[:1] in "{[" else v


def main():
    src, out = sys.argv[1], sys.argv[2]
    plan = json.load(open(os.path.join(src, "plan.json")))
    tiles = {}
    for key, f in plan.get("single", {}).items():
        tiles[key] = base64.b64decode(text(os.path.join(src, f)))
    for f in sorted(os.listdir(src)):
        if f.startswith("b8_"):
            for key, b64 in text(os.path.join(src, f)).items():
                tiles[key] = base64.b64decode(b64)
    entries = []
    for key, data in tiles.items():
        x, y = map(int, key.split("_"))
        entries.append((zxy_to_tileid(10, x, y), data))
    entries.append((zxy_to_tileid(0, 0, 0), base64.b64decode(text(os.path.join(src, "major.js")))))
    entries.sort(key=lambda e: e[0])
    with open(os.path.join(out, "reach.pmtiles"), "wb") as fh:
        w = Writer(fh)
        for tid, data in entries:
            w.write_tile(tid, data)
        w.finalize(
            {"tile_type": TileType.UNKNOWN, "tile_compression": Compression.GZIP, "min_zoom": 0, "max_zoom": 10,
             "min_lon_e7": int(16 * 1e7), "min_lat_e7": int(-35 * 1e7), "max_lon_e7": int(33 * 1e7), "max_lat_e7": int(-22 * 1e7),
             "center_zoom": 5, "center_lon_e7": int(25 * 1e7), "center_lat_e7": int(-29 * 1e7)},
            {"name": "reach", "attribution": "Roads: OpenStreetMap contributors (ODbL)"},
        )
    tr = text(os.path.join(src, "transit.js"))
    t = json.dumps(tr, separators=(",", ":"), ensure_ascii=False)
    open(os.path.join(out, "reach-transit.json"), "w", encoding="utf-8").write(t)
    print(f"reach.pmtiles: {len(entries) - 1} z10 tiles + major; reach-transit.json {len(t) / 1e6:.1f} MB, {len(tr['routes'])} routes")


if __name__ == "__main__":
    main()
