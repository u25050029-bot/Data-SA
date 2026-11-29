#!/usr/bin/env python3
"""Image packs for the year slider (website x:tl), from the round 2 timeline images.

    python tools/webpack/build_tl_packs.py TIMELINE_MAP_READY_DIR OUT_DIR

TIMELINE_MAP_READY_DIR is grid-of-sa/timeline/map_ready (tl.json, assets.json and the tl_*.png images). Only the images the
website put in its asset store (assets.json) are packed, so the app shows the same years:
  raster-tlb<year>   built-up area (GHSL), 1975 to 2030 in 5-year steps        bounds from tl.json meta.built
  raster-tln<year>   NO2 from Sentinel-5P, yearly                              bounds from meta.s5p
  raster-tlc<year>   methane (CH4) from Sentinel-5P, yearly
  raster-tlwocc      surface water, how often wet (JRC)                        16..34 E, 35..22 S
  raster-tlwchg      surface water change since 1984 (JRC transitions)
Like the website (deck.gl BitmapLayer without LNGLAT), each image is stretched over its bounds in Web Mercator.
"""
import base64, gzip, json, os, sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_raster_packs import Source, render_tiles, write_pack  # noqa: E402


def main():
    src, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    j = json.load(open(os.path.join(src, "tl.json")))
    tl = json.loads(gzip.decompress(base64.b64decode(j))) if isinstance(j, str) else j
    meta = tl["meta"]
    assets = json.load(open(os.path.join(src, "assets.json")))
    jobs = []
    for key in sorted(assets):
        kind, _, rest = key.partition("_")
        png = os.path.join(src, f"tl_{key}.png")
        if kind == "built":
            jobs.append((f"raster-tlb{rest}", png, meta["built"]["bounds"], 3, 8, Image.BILINEAR, f"Built-up area {rest}", meta["built"]["credit"]))
        elif kind in ("no2", "ch4"):
            jobs.append((f"raster-tl{'n' if kind == 'no2' else 'c'}{rest}", png, meta["s5p"]["bounds"], 3, 6, Image.BILINEAR,
                         f"{'NO2' if kind == 'no2' else 'Methane'} {rest}", meta["s5p"]["credit"]))
        elif kind == "water":
            name = "raster-tlwocc" if rest == "occurrence" else "raster-tlwchg"
            jobs.append((name, png, meta["water"]["bounds"], 3, 9, Image.NEAREST,
                         "Surface water, how often wet" if rest == "occurrence" else "Surface water change since 1984",
                         "EC JRC / Google Global Surface Water"))
    for name, png, b, z0, z1, rs, title, attr in jobs:
        tiles = list(render_tiles([Source(png, b)], z0, z1, rs))
        path = os.path.join(out, name + ".pmtiles")
        n = write_pack(path, tiles, title, b, z0, z1, attr)
        print(f"{name}: {n} tiles, {os.path.getsize(path) / 1e6:.1f} MB", flush=True)


if __name__ == "__main__":
    main()
