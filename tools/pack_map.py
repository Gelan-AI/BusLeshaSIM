"""Pack downloaded Shortbread tiles and OSRM routes into an offline game asset."""
import gzip
import json
import math
import sys
from collections import Counter
from pathlib import Path

LON, LAT = 87.135, 53.765
NORTH_METERS = 111195
EAST_METERS = NORTH_METERS * math.cos(math.radians(LAT))


def read_varint(data, position):
    value = shift = 0
    while True:
        byte = data[position]
        position += 1
        value |= (byte & 127) << shift
        if byte < 128:
            return value, position
        shift += 7


def fields(data):
    pos = 0
    while pos < len(data):
        tag, pos = read_varint(data, pos)
        typ = tag & 7
        if typ == 0:
            value, pos = read_varint(data, pos)
        elif typ == 2:
            size, pos = read_varint(data, pos)
            value = data[pos:pos + size]
            pos += size
        else:
            size = {1: 8, 5: 4}[typ]
            value = data[pos:pos + size]
            pos += size
        yield tag >> 3, value


def sequence(data):
    pos = 0
    while pos < len(data):
        value, pos = read_varint(data, pos)
        yield value


def tile_layers(path):
    data = path.read_bytes()
    if data.startswith(b'\x1f\x8b'):
        data = gzip.decompress(data)
    for field, raw_layer in fields(data):
        if field != 3:
            continue
        keys, values, features = [], [], []
        name, extent = '', 4096
        for key, value in fields(raw_layer):
            if key == 1:
                name = value.decode()
            elif key == 2:
                features.append(value)
            elif key == 3:
                keys.append(value.decode())
            elif key == 4:
                kind, val = next(fields(value), (0, None))
                values.append(val.decode() if kind == 1 else val)
            elif key == 5:
                extent = value
        yield name, extent, keys, values, features


def xy(lon, lat):
    return [round((lon - LON) * EAST_METERS, 1), round((LAT - lat) * NORTH_METERS, 1)]


def project(x, y, tile, extent):
    z, tx, ty = tile
    scale = 2 ** z
    lon = (tx + x / extent) / scale * 360 - 180
    lat = math.degrees(math.atan(math.sinh(math.pi * (1 - 2 * (ty + y / extent) / scale))))
    return xy(lon, lat)


def feature_geometry(raw, keys, values, tile, extent):
    vals = dict(fields(raw))
    indices = list(sequence(vals.get(2, b'')))
    tags = {keys[k]: values[v] for k, v in zip(indices[::2], indices[1::2])}
    commands = iter(sequence(vals.get(4, b'')))
    paths, x, y = [], 0, 0
    for cmd in commands:
        method, count = cmd & 7, cmd >> 3
        if method == 7:
            if paths and paths[-1]:
                paths[-1].append(paths[-1][0])
        else:
            for _ in range(count):
                dx, dy = next(commands), next(commands)
                x += (dx >> 1) ^ -(dx & 1)
                y += (dy >> 1) ^ -(dy & 1)
                point = project(x, y, tile, extent)
                if method == 1:
                    paths.append([])
                paths[-1].append(point)
    return vals.get(3), tags, paths


def coords(route_file):
    return json.loads(route_file.read_text())


STREETS = {'motorway': 5, 'trunk': 5, 'primary': 5, 'secondary': 4,
           'tertiary': 3, 'residential': 2, 'unclassified': 2, 'living_street': 1,
           'service': 1, 'pedestrian': 0, 'track': 0, 'footway': 0, 'path': 0,
           'rail': 6, 'tram': 6, 'cycleway': 0}
LAND = {'forest': 1, 'wood': 1, 'park': 1, 'grass': 1, 'grassland': 1,
        'scrub': 1, 'meadow': 1, 'industrial': 2, 'railway': 2,
        'commercial': 2, 'residential': 3, 'cemetery': 1, 'recreation_ground': 1}


def bounds(points):
    return [math.floor(min(p[0] for p in points)), math.floor(min(p[1] for p in points)),
            math.ceil(max(p[0] for p in points)), math.ceil(max(p[1] for p in points))]


def features_by_zoom(source):
    groups = {z: {'roads': [], 'land': [], 'water': [], 'buildings': [], 'labels': []}
              for z in [13, 14]}
    for path in sorted(source.glob('tile_*')):
        tile = tuple(map(int, path.name.split('_')[1:]))
        group = groups[tile[0]]
        for layer, extent, keys, values, features in tile_layers(path):
            if layer not in {'place_labels', 'land', 'water_polygons', 'streets', 'buildings'}:
                continue
            for raw in features:
                _, tags, paths = feature_geometry(raw, keys, values, tile, extent)
                kind = tags.get('kind', '')
                for pts in paths:
                    if layer == 'place_labels' and pts and tags.get('name'):
                        if kind in {'suburb', 'neighbourhood', 'quarter', 'city', 'town', 'village'}:
                            group['labels'].append([tags.get('name_ru', tags['name']), kind, pts[0]])
                    elif layer == 'streets' and len(pts) >= 2:
                        road = STREETS.get(kind.removesuffix('_link'))
                        if road is not None and not tags.get('tunnel') and (road or tile[0] == 14):
                            group['roads'].append([road, int(bool(tags.get('bridge'))), bounds(pts), pts])
                    elif len(pts) >= 4 and layer == 'land' and kind in LAND:
                        group['land'].append([LAND[kind], bounds(pts), pts])
                    elif len(pts) >= 4 and layer == 'water_polygons':
                        group['water'].append([0, bounds(pts), pts])
                    elif len(pts) >= 4 and layer == 'buildings' and tile[0] == 14:
                        group['buildings'].append([0, bounds(pts), pts])
    return groups


def trip_data(raw):
    title = {'5': ['Ж/д вокзал', 'Абашево', 'Через центр и Кузнецкий район'],
             '7': ['Ж/д вокзал', 'Трест КМС', 'Запсибовский мост и Заводской район'],
             '55': ['Доминго', 'Промышленная', 'Улица Кирова и Кондомское шоссе'],
             '70': ['Советская площадь', 'Веры Соломиной', 'Центр и Куйбышевский район'],
             '71': ['Космонавтов', 'Ж/д вокзал', 'Новоильинка и Ильинский мост'],
             '88': ['ЦВТИ', 'СШМНУ', 'Центр, вокзал и Кузнецкий район']}
    result = []
    for route in raw:
        number = route['number']
        start, end, description = title[number]
        geometry = []
        stops, streets = [], []
        distance = 0

        def append(lon, lat):
            nonlocal distance
            p = xy(lon, lat)
            if geometry and p == geometry[-1]:
                return
            if geometry:
                distance += math.dist(p, geometry[-1])
            geometry.append(p)

        for i, stop in enumerate(route['stops']):
            if i:
                for step in route['route']['legs'][i - 1]['steps']:
                    if step['name'] and (not streets or streets[-1][1] != step['name']):
                        streets.append([round(distance, 1), step['name']])
                    for point in step['geometry']['coordinates']:
                        append(*point)
            append(*route['waypoints'][i]['location'])
            stops.append({'name': stop['name'], 'at': round(distance, 1),
                          'point': geometry[-1], 'platform': xy(stop['lon'], stop['lat'])})
        result.append({'number': number, 'start': start, 'end': end, 'description': description,
                       'source': route['source'], 'distance': round(distance, 1), 'bounds': bounds(geometry),
                       'geometry': geometry, 'stops': stops, 'streets': streets})
    return result


if __name__ == '__main__':
    source = Path(sys.argv[1])
    target = Path(sys.argv[2])
    map_layers = features_by_zoom(source)
    routes = trip_data(coords(source / 'routes.json'))
    target.mkdir(parents=True, exist_ok=True)
    for name, value in [('routes', routes), ('overview', map_layers[13]), ('world', map_layers[14])]:
        path = target / (name + '.json')
        path.write_text(json.dumps(value, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')
        print(path, path.stat().st_size)
    print({z: Counter({key: len(rows) for key, rows in groups.items()}) for z, groups in map_layers.items()})
