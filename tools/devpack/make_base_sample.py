"""Build the place index and street-map sample from find.json and six OSM API map extracts.

Requires h3, mapbox-vector-tile, shapely, pmtiles, numpy and pillow.
"""
import argparse
from collections import defaultdict
import gzip
import json
import math
from pathlib import Path
import xml.etree.ElementTree as ET

import h3
import mapbox_vector_tile
from shapely import clip_by_rect
from shapely.geometry import LineString, Point, Polygon
from pmtiles.tile import Compression, TileType, zxy_to_tileid
from make_city_samples import CITIES, write_pack

ROAD_CLASSES = dict(motorway=0, trunk=1, primary=2, secondary=3, tertiary=4,
                   unclassified=5, residential=6, living_street=6, service=7, track=7)

LANDMARKS = {
    'amenity': {'hospital', 'clinic', 'school', 'university', 'college', 'library',
                'townhall', 'fire_station', 'police', 'fuel', 'place_of_worship',
                'cafe', 'restaurant', 'theatre', 'bus_station'},
    'shop': {'supermarket'}, 'railway': {'station'}, 'aeroway': {'aerodrome'},
    'tourism': {'museum', 'viewpoint'}, 'leisure': {'park'},
}


def landmark_kind(tags):
    return next((tags[key] for key, values in LANDMARKS.items() if tags.get(key) in values), None)


def project(lon, lat):
    return (lon + 180) / 360, 0.5 + math.asinh(math.tan(math.radians(lat))) / (2 * math.pi)


def add(tiles, name, geom, props, start, end=14):
    left, bottom, right, top = geom.bounds
    for z in range(start, end + 1):
        n = 2 ** z
        for x in range(int(left * n), int(right * n) + 1):
            for y in range(int((1-top)*n), int((1-bottom)*n) + 1):
                bounds = (x/n, 1-(y+1)/n, (x+1)/n, 1-y/n)
                part = geom if geom.geom_type == 'Point' else clip_by_rect(geom, *bounds)
                if not part.is_empty:
                    tiles[z, x, y][name].append(dict(geometry=part, properties=props))


def save(out, name, tiles, credit, title):
    records = {}
    schema = {}
    for (z, x, y), layers in tiles.items():
        n = 2 ** z
        for layer, features in layers.items():
            entry = schema.setdefault(layer, dict(id=layer, fields={}, minzoom=z, maxzoom=z))
            entry['minzoom'] = min(entry['minzoom'], z)
            entry['maxzoom'] = max(entry['maxzoom'], z)
            for feature in features:
                for key, value in feature['properties'].items():
                    entry['fields'][key] = 'String' if isinstance(value, str) else 'Number'
        options = dict(quantize_bounds=(x/n, 1-(y+1)/n, (x+1)/n, 1-y/n))
        raw = mapbox_vector_tile.encode([dict(name=k, features=v) for k, v in layers.items()],
                                        default_options=options)
        records[zxy_to_tileid(z, x, y)] = gzip.compress(raw, mtime=0)
    write_pack(out, name, records, TileType.MVT, Compression.GZIP, credit, title, list(schema.values()))


def main(out, cache):
    data = json.loads((out / 'find.json').read_text(encoding='utf8'))
    base, places = [defaultdict(lambda: defaultdict(list)) for _ in range(2)]
    names = {name: (x, y, rank) for name, x, y, rank in data['places']}
    for name, x, y in CITIES:
        names.setdefault(name, (x, y, 3))
    for name, (x, y, rank) in names.items():
        point = Point(*project(x, y))
        add(places, 'place', point, dict(id=name, name=name, kind='settlement'), 5)
        add(base, 'place', point, dict(name=name, r=rank), 5 if rank <= 2 else 10)
    road_cells = defaultdict(int)
    seen = set()
    landmark_ids = set()
    for city, _, _ in CITIES:
        root = ET.parse(cache / (city + '.osm')).getroot()
        nodes = {n.get('id'): project(float(n.get('lon')), float(n.get('lat'))) for n in root.findall('node')}
        for el in root:
            if el.tag not in ('node', 'way'):
                continue
            tags = {t.get('k'): t.get('v') for t in el.findall('tag')}
            kind = landmark_kind(tags)
            key = el.tag + '/' + el.get('id')
            if not kind or key in landmark_ids:
                continue
            if el.tag == 'node':
                point = Point(nodes[el.get('id')])
            else:
                coords = [nodes.get(nd.get('ref')) for nd in el.findall('nd')]
                if len(coords) < 4 or coords[0] != coords[-1] or None in coords:
                    continue
                point = Polygon(coords).representative_point()
            add(base, 'poi', point, dict(k=kind, name=tags.get('name', ''), id=key), 14)
            landmark_ids.add(key)
        for way in root.findall('way'):
            tags = {t.get('k'): t.get('v') for t in way.findall('tag')}
            road = tags.get('highway', '').removesuffix('_link')
            if road not in ROAD_CLASSES or way.get('id') in seen:
                continue
            coords = [nodes.get(n.get('ref')) for n in way.findall('nd')]
            if len(coords) < 2 or None in coords:
                continue
            seen.add(way.get('id'))
            rank = ROAD_CLASSES[road]
            props = {k: tags[k] for k in ('name','ref') if k in tags}
            props.update(r=rank, bridge=int(tags.get('bridge','no') != 'no'),
                         tunnel=int(tags.get('tunnel','no') != 'no'))
            line = LineString(coords)
            mid = line.interpolate(0.5, normalized=True)
            lat = math.degrees(math.atan(math.sinh((mid.y - 0.5) * 2 * math.pi)))
            for res in range(5, 10):
                road_cells[h3.latlng_to_cell(lat, mid.x * 360 - 180, res)] += 1
            add(base, 'road', line, props, max(10, {5:11, 6:12, 7:14}.get(rank,10)))
    hexes = defaultdict(lambda: defaultdict(list))
    levels = {5:(4,5), 6:(6,7), 7:(8,9), 8:(10,10), 9:(11,13)}
    for cell, count in road_cells.items():
        res = h3.get_resolution(cell)
        polygon = Polygon([project(lon, lat) for lat, lon in h3.cell_to_boundary(cell)])
        add(hexes, 'hex', polygon, dict(h3=cell, res=res, metric='sample_road_way_count',
                                       v=count, n=count), *levels[res])
    save(out, 'h3', hexes, '© OpenStreetMap contributors (ODbL)',
         'Road ways by midpoint, six city extracts')
    save(out, 'places', places, 'Grid of SA development gazetteer', 'Selected South African settlements')
    save(out, 'base', base, '© OpenStreetMap contributors (ODbL), Grid of SA development gazetteer',
         'Selected settlements and six city street extracts')
    print(len(names), 'places;', len(seen), 'road ways;', len(landmark_ids), 'landmarks')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    parser.add_argument('cache', type=Path)
    args = parser.parse_args()
    main(args.out, args.cache)
