#!/usr/bin/env python3
"""Elevation pack for the desktop app: dem.pmtiles, the website's terrain tiles as PNG.

    python3 build_dem_pack.py SA_TERRAIN_RGB.pmtiles OUT_DIR

SA_TERRAIN_RGB.pmtiles is grid-of-sa/terrain/sa-terrain-rgb-z0-10.pmtiles (Copernicus DEM GLO-30, 256 px lossless
WebP, Mapbox terrain-RGB: height_m = (R*65536 + G*256 + B) * 0.1 - 10000). The app reads PNG only, so each tile is
re-encoded losslessly. Used for the Measure elevation profile and the raised 3D terrain, as on the website.
Licence: Copernicus DEM, free with attribution ("Elevation: Copernicus DEM GLO-30 (ESA/EU)").
"""
import io, os, sys

from PIL import Image
from pmtiles.reader import MmapSource, Reader, all_tiles
from pmtiles.tile import Compression, TileType, zxy_to_tileid
from pmtiles.writer import Writer


def main():
    src, out = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)
    with open(src, "rb") as f:
        r = Reader(MmapSource(f))
        h = r.header()
        tiles = []
        for (z, x, y), data in all_tiles(r.get_bytes):
            im = Image.open(io.BytesIO(data)).convert("RGB")
            b = io.BytesIO()
            im.save(b, "PNG", optimize=True)
            tiles.append((zxy_to_tileid(z, x, y), b.getvalue()))
    tiles.sort(key=lambda t: t[0])
    path = os.path.join(out, "dem.pmtiles")
    with open(path, "wb") as f:
        w = Writer(f)
        for tid, data in tiles:
            w.write_tile(tid, data)
        w.finalize({"tile_type": TileType.PNG, "tile_compression": Compression.NONE, "min_zoom": h["min_zoom"], "max_zoom": h["max_zoom"],
                    "min_lon_e7": h["min_lon_e7"], "min_lat_e7": h["min_lat_e7"], "max_lon_e7": h["max_lon_e7"], "max_lat_e7": h["max_lat_e7"],
                    "center_zoom": h["min_zoom"], "center_lon_e7": h["center_lon_e7"], "center_lat_e7": h["center_lat_e7"]},
                   {"name": "Grid of SA elevation (terrain-RGB)", "attribution": "Elevation: Copernicus DEM GLO-30 (ESA/EU)"})
    print(f"dem.pmtiles: {len(tiles)} tiles, {os.path.getsize(path) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
