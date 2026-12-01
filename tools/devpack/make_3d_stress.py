"""Generate synthetic buildings and hills for --bench3d. Requires pmtiles and Pillow.

python tools/devpack/make_3d_stress.py build/stress-data
gsa --data build/stress-data --bench3d --size 1280x820
"""
import argparse
import gzip
import io
import math
from pathlib import Path

from PIL import Image
from pmtiles.tile import Compression, TileType, zxy_to_tileid
from pmtiles.writer import Writer


def varint(n):
    out = bytearray()
    while n >= 128:
        out.append((n & 127) | 128)
        n >>= 7
    out.append(n)
    return out


def buildings(side):
    # GSB rectangles use separate delta-encoded centre, length, width and angle columns.
    count = side * side
    centres = [(int((x + .5) * 16384 / side), int((y + .5) * 16384 / side))
               for y in range(side) for x in range(side)]
    data = varint(count) + varint(0) + bytes([8]) * count
    for column in zip(*centres):
        previous = 0
        for coord in column:
            delta = coord - previous
            data.extend(varint(2 * delta if delta >= 0 else -2 * delta - 1))
            previous = coord
    data.extend(bytes(70 + i % 27 for i in range(count)))
    data.extend(bytes(48 + i % 19 for i in range(count)))
    data.extend(bytes(count))
    for i in range(count):
        data.extend(varint(12 + (i * 43 % 180)))
    return gzip.compress(bytes(data), mtime=0)


def terrain(z, tx, ty):
    image = Image.new("RGB", (128, 128))
    pixels = bytearray()
    for y in range(128):
        for x in range(128):
            wx = (tx + x / 127) * 2 ** (10 - z)
            wy = (ty + y / 127) * 2 ** (10 - z)
            height = 1400 + 85 * math.sin(wx * 16) + 55 * math.cos(wy * 18)
            pixels.extend(round((height + 10000) * 10).to_bytes(3, "big"))
    image.frombytes(bytes(pixels))
    png = io.BytesIO()
    image.save(png, format="PNG")
    return png.getvalue()


def landmark_pack(packs, cx, cy, side):
    import mapbox_vector_tile
    from shapely.geometry import Point
    from make_base_sample import LANDMARKS

    kinds = sorted(set.union(*LANDMARKS.values()))
    tiles = {}
    z = 14
    for x in range(int(cx * 2**z) - 1, int(cx * 2**z) + 2):
        for y in range(int(cy * 2**z) - 1, int(cy * 2**z) + 2):
            features = []
            for i in range(side**2):
                kind = kinds[i % len(kinds)]
                point = Point((i % side + .5) * 4096 / side, (i // side + .5) * 4096 / side)
                props = dict(k=kind, name=f'Test {kind} {i}', id=f'{x}/{y}/{i}')
                features.append(dict(geometry=point, properties=props))
            blob = mapbox_vector_tile.encode(dict(name='poi', features=features))
            tiles[zxy_to_tileid(z, x, y)] = gzip.compress(blob, mtime=0)
    with (packs / 'base.pmtiles').open('wb') as f:
        writer = Writer(f)
        for tile_id, payload in sorted(tiles.items()):
            writer.write_tile(tile_id, payload)
        writer.finalize(dict(tile_type=TileType.MVT, tile_compression=Compression.GZIP),
                        dict(name='Synthetic landmark icons', vector_layers=[dict(id='poi')]))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--side", type=int, choices=range(8, 129), default=80, metavar="8..128")
    parser.add_argument("--icon-side", type=int, choices=range(1, 65), metavar="1..64",
                        help="add a square grid of labelled landmarks per street tile (requires the base sample dependencies)")
    args = parser.parse_args()
    # Require a new directory so the generated packs cannot replace production data.
    packs = args.directory / "packs"
    packs.mkdir(parents=True, exist_ok=False)
    cx = (27.77 + 180) / 360
    cy = (1 - math.asinh(math.tan(math.radians(-26.10))) / math.pi) / 2
    if args.icon_side:
        landmark_pack(packs, cx, cy, args.icon_side)
        print(f"{9 * args.icon_side**2:,} synthetic landmarks")
    for name, zooms in [("buildings", [12]), ("dem", range(6, 11))]:
        rects = buildings(args.side) if name == "buildings" else None
        tiles = []
        for z in zooms:
            tx, ty = int(cx * 2**z), int(cy * 2**z)
            for x in range(tx - 1, tx + 2):
                for y in range(ty - 1, ty + 2):
                    tiles.append((zxy_to_tileid(z, x, y), rects or terrain(z, x, y)))
        with (packs / (name + ".pmtiles")).open("wb") as f:
            writer = Writer(f)
            for tile_id, payload in sorted(tiles):
                writer.write_tile(tile_id, payload)
            writer.finalize({"tile_type": TileType.UNKNOWN if rects else TileType.PNG,
                             "tile_compression": Compression.GZIP if rects else Compression.NONE},
                            {"name": "Synthetic benchmark " + name, "attribution": "Generated test geometry"})
    print(f"{9 * args.side**2:,} synthetic buildings and 45 elevation tiles in {packs}")


if __name__ == "__main__":
    main()
