"""Build the sharper hazard image packs (website hzx, 29 Nov 2026) for the desktop app.

    python tools/webpack/build_hzx_packs.py HZX_MAP_DIR OUT_DIR [--only fire b19 flood]

HZX_MAP_DIR is grid-of-sa/hazards/hzx_2026-11-29/map (fire/, b19/, flood/ with palette PNG chunks in Web
Mercator and meta.json bounds). Writes raster-fire.pmtiles (VIIRS fire years 2012-2025, z3-10),
raster-b19.pmtiles (2019 burn scars by month, z3-12) and raster-flood.pmtiles (JRC river flood zones
sharpened to 30 m plus low ground near smaller streams, z3-12), and hzx.json with the three palettes
(colour -> code) for the app's "what is here" lines. Tiles are cut with nearest-neighbour sampling so every
pixel keeps an exact palette colour. Same zoom bands as the website: overview below z8, z10 grid z8-10,
z12 chunks from z11.

Credits: NASA FIRMS; ESA CCI Fire_cci (doi:10.5285/4c5feb539f1f44308ca7ec26e0bb7316); CEMS/JRC flood
hazard maps v2.1.2 (CC BY 4.0); Copernicus DEM GLO-30.
"""
import argparse, io, json, os, sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_raster_packs import Source, write_pack  # noqa: E402

Image.MAX_IMAGE_PIXELS = None
BOUNDS = [16.171875, -35.173808, 33.046875, -21.943046]


def tiles(bands):
    """bands: [(sources, zmin, zmax)]; yields (z, x, y, png) with overlapping edges composited."""
    for sources, zmin, zmax in bands:
        for z in range(zmin, zmax + 1):
            n = 1 << z
            out = {}
            for s in sources:
                im = s.image()
                W, H = im.size
                for tx in range(int(s.x0 * n), min(n - 1, int(s.x1 * n)) + 1):
                    for ty in range(int(s.y0 * n), min(n - 1, int(s.y1 * n)) + 1):
                        u0 = (tx / n - s.x0) / (s.x1 - s.x0) * W
                        u1 = ((tx + 1) / n - s.x0) / (s.x1 - s.x0) * W
                        v0 = (ty / n - s.y0) / (s.y1 - s.y0) * H
                        v1 = ((ty + 1) / n - s.y0) / (s.y1 - s.y0) * H
                        t = im.transform((256, 256), Image.EXTENT, (u0, v0, u1, v1), resample=Image.NEAREST, fillcolor=(0, 0, 0, 0))
                        if t.getchannel("A").getbbox() is None:
                            continue
                        k = (tx, ty)
                        if k in out:
                            t = Image.alpha_composite(Image.open(io.BytesIO(out[k])).convert("RGBA"), t)
                        b = io.BytesIO()
                        t.save(b, "PNG", optimize=True)
                        out[k] = b.getvalue()
                s.release()
            print(f"  z{z}: {len(out)} tiles", flush=True)
            for (tx, ty), data in sorted(out.items()):
                yield z, tx, ty, data


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("map_dir")
    ap.add_argument("out")
    ap.add_argument("--only", nargs="*")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    meta = {k: json.load(open(os.path.join(a.map_dir, k, "meta.json"))) for k in ("fire", "b19", "flood")}

    def src(k, name, b):
        return Source(os.path.join(a.map_dir, k, name if name.endswith(".png") else name + ".png"), b)

    def lv(k):
        m = meta[k]["lv"]
        return [[src(k, u, b) for _, u, b in m[z]] for z in sorted(m, key=float)]

    f = meta["fire"]
    jobs = {
        "fire": ([([src("fire", "lo", f["lo"])], 3, 7), ([src("fire", n, b) for n, b in f["chunks"]], 8, 10)],
                 "Fire history 2012-2025", "NASA FIRMS VIIRS 375 m active fires"),
        "b19": (list(zip(lv("b19"), (3, 8, 11), (7, 10, 12))), "Burn scars 2019",
                "ESA CCI Fire_cci Small Fire Dataset v2.0 (doi:10.5285/4c5feb539f1f44308ca7ec26e0bb7316)"),
        "flood": (list(zip(lv("flood"), (3, 8, 11), (7, 10, 12))), "Flood-prone land",
                  "CEMS/JRC GloFAS flood hazard maps v2.1.2 (CC BY 4.0) on Copernicus DEM GLO-30"),
    }
    for name, (bands, title, attr) in jobs.items():
        if a.only and name not in a.only:
            continue
        print(name, flush=True)
        n = write_pack(os.path.join(a.out, f"raster-{name}.pmtiles"), tiles(bands), title, BOUNDS, 3, bands[-1][2], attr)
        print(f"raster-{name}.pmtiles: {n} tiles, {os.path.getsize(os.path.join(a.out, f'raster-{name}.pmtiles')) / 1e6:.1f} MB", flush=True)
    hz = {"fire": {"pal": f["pal"], "years": f.get("years")}, "b19": {"pal": meta["b19"]["pal"]}, "flood": {"pal": meta["flood"]["pal"]}}
    json.dump(hz, open(os.path.join(a.out, "hzx.json"), "w"), separators=(",", ":"))


if __name__ == "__main__":
    main()
