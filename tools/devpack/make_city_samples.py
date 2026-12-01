"""Build six real city samples from Microsoft footprints and AWS Terrarium tiles.

Inputs: the three gzipped South Africa GeoJSONL shards listed in devdata/README.md.
Requires pmtiles, NumPy and Pillow. Only the elevation tiles are fetched here.
"""
import argparse
from collections import defaultdict
import gzip
import io
import json
import math
from pathlib import Path
from urllib.request import urlopen

import numpy as np
from PIL import Image
from pmtiles.tile import Compression, TileType, tileid_to_zxy, zxy_to_tileid
from pmtiles.writer import Writer

from make_3d_stress import varint


CITIES = [
    ("Noordheuwel", 27.792, -26.086), ("Krugersdorp", 27.770, -26.100),
    ("Johannesburg", 28.047, -26.204), ("Pretoria", 28.188, -25.746),
    ("Cape Town", 18.424, -33.925), ("Roodepoort", 27.873, -26.162),
]
BUILDING_CREDIT = "Microsoft Global ML Building Footprints, CDLA Permissive 2.0. Selected outlines; displayed heights are estimated."
TERRAIN_CREDIT = "Mapzen Terrain Tiles via AWS Open Data. SRTM and GMTED2010 courtesy of USGS; ETOPO1 courtesy of NOAA and the National Geophysical Data Center."


def tile(lon, lat, z):
    return int((lon + 180) / 360 * 2**z), int((1 - math.asinh(math.tan(math.radians(lat))) / math.pi) / 2 * 2**z)


def latitude(tile_y, z):
    return math.degrees(math.atan(math.sinh(math.pi * (1 - 2 * tile_y / 2**z))))


def signed(n):
    return varint(2 * n if n >= 0 else -2 * n - 1)


def encode_polygons(rings):
    # GSB1 polygon records. Kind 3 means an unclassified building; omit height
    # to use the viewer's documented footprint-area estimate.
    data = varint(0) + varint(len(rings)) + bytes([3]) * len(rings)
    for ring in rings:
        data.extend(varint(len(ring)))
    last_start = (0, 0)
    for ring in rings:
        prev = last_start
        for x, y in ring:
            data.extend(signed(x - prev[0]) + signed(y - prev[1]))
            prev = (x, y)
        last_start = ring[0]
    return gzip.compress(bytes(data), mtime=0)


def building_tiles(files):
    rings = defaultdict(list)
    counts = defaultdict(int)
    for path in files:
        with gzip.open(path, "rt", encoding="utf-8") as src:
            for line in src:
                geometry = json.loads(line)["geometry"]
                if geometry["type"] != "Polygon" or len(geometry["coordinates"]) != 1:
                    continue  # the building pack supports single-ring footprints
                points = geometry["coordinates"][0][:-1]
                if len(points) < 3:
                    continue
                lon, lat = points[0][:2]
                city = next((name for name, cx, cy in CITIES
                             if abs(lon - cx) < 0.018 and abs(lat - cy) < 0.015), None)
                if city is None:
                    continue
                x, y = tile(lon, lat, 12)
                west = x / 4096 * 360 - 180
                south, north = latitude(y + 1, 12), latitude(y, 12)
                ring = [(round((p[0] - west) * 4096 / 360 * 16384),
                         round((p[1] - south) / (north - south) * 16384)) for p in points]
                if len(set(ring)) >= 3:
                    rings[zxy_to_tileid(12, x, y)].append(ring)
                    counts[city] += 1
    if len(counts) != len(CITIES):
        raise ValueError(f"Missing source coverage: {dict(counts)}")
    print(dict(counts), flush=True)
    return {tid: encode_polygons(group) for tid, group in rings.items()}


def png(array):
    output = io.BytesIO()
    Image.fromarray(array.astype(np.uint8)).save(output, format="PNG")
    return output.getvalue()


def elevation_tiles(cache):
    heights, relief = {}, {}
    for _, lon, lat in CITIES:
        for z in range(6, 11):
            tx, ty = tile(lon, lat, z)
            for x in range(tx - 1, tx + 2):
                for y in range(ty - 1, ty + 2):
                    tid = zxy_to_tileid(z, x, y)
                    if tid in heights:
                        continue
                    path = cache / f"terrain-{z}-{x}-{y}.png"
                    if not path.exists():
                        with urlopen(f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png", timeout=45) as response:
                            payload = response.read()
                        Image.open(io.BytesIO(payload)).verify()
                        path.write_bytes(payload)
                    a = np.asarray(Image.open(path).convert("RGB")).astype(np.int32)
                    metres = a[:, :, 0] * 256 + a[:, :, 1] + a[:, :, 2] / 256 - 32768
                    v = np.rint((metres.reshape(64, 4, 64, 4).mean(axis=(1, 3)) + 10000) * 10).astype(np.int32)
                    heights[tid] = png(np.stack([v >> 16, v >> 8, v], axis=2))
                    spacing = 40075016.7 * math.cos(math.radians(latitude(y + .5, z))) / (2**z * 256)
                    dy, dx = np.gradient(metres, spacing)
                    shade = np.clip(0.5 + (dx + dy) / (1 + np.hypot(dx, dy)), 0, 1)
                    relief[tid] = png(np.stack([28 + 82 * shade, 43 + 80 * shade, 48 + 70 * shade], axis=2))
    return heights, relief


def write_pack(out, name, tiles, kind, compression, credit, title=None, vector_layers=None):
    coords = [tileid_to_zxy(tid) for tid in tiles]
    bounds = [min(x / 2**z * 360 - 180 for z, x, y in coords), min(latitude(y + 1, z) for z, x, y in coords),
              max((x + 1) / 2**z * 360 - 180 for z, x, y in coords), max(latitude(y, z) for z, x, y in coords)]
    header = dict(zip(("min_lon_e7", "min_lat_e7", "max_lon_e7", "max_lat_e7"), [round(v * 1e7) for v in bounds]))
    header.update(tile_type=kind, tile_compression=compression)
    metadata = {"name": title or name + " (six South African city samples)", "attribution": credit}
    if vector_layers:
        metadata["vector_layers"] = vector_layers
    if name == "buildings":
        metadata["sample_places"] = [dict(name=n, lon=x, lat=y) for n, x, y in CITIES]
    path = out / (name + ".pmtiles")
    staging = path.with_suffix(".tmp")
    with staging.open("wb") as f:
        writer = Writer(f)
        for tid, payload in sorted(tiles.items()):
            writer.write_tile(tid, payload)
        writer.finalize(header, metadata)
    staging.replace(path)
    print(f"{name}: {len(tiles)} tiles", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("cache", type=Path)
    parser.add_argument("shards", type=Path, nargs=3)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    args.cache.mkdir(parents=True, exist_ok=True)
    footprints = building_tiles(args.shards)
    heights, relief = elevation_tiles(args.cache)
    write_pack(args.output, "buildings", footprints, TileType.UNKNOWN, Compression.GZIP, BUILDING_CREDIT)
    write_pack(args.output, "dem", heights, TileType.PNG, Compression.NONE, TERRAIN_CREDIT)
    write_pack(args.output, "raster-relief", relief, TileType.PNG, Compression.NONE, TERRAIN_CREDIT)
