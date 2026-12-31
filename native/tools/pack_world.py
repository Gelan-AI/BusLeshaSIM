"""Combine the OSM map, official stop coordinates and Terrarium height tiles."""
from collections import Counter
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

ORIGIN = (87.135, 53.765)
Z = 11
METERS = 111195.0
X_SCALE = METERS * math.cos(math.radians(ORIGIN[1]))
GRID = (-9500, -18800, 32, 950, 820)


def world(lon, lat):
    return [(lon - ORIGIN[0]) * X_SCALE, (ORIGIN[1] - lat) * METERS]


def read_images(folder):
    images = {}
    for png in folder.glob('*.png'):
        _, x, y = map(int, png.stem.split('_'))
        raw = subprocess.check_output(['convert', str(png), '-depth', '8', 'rgb:-'])
        if len(raw) != 256 * 256 * 3:
            raise ValueError(f'Unexpected tile format {png.name}')
        images[x, y] = raw
    return images


def terrain(images):
    def pixel(x, y):
        tile = images.get((x // 256, y // 256))
        if tile is None:
            return 192.0
        pos = ((y % 256) * 256 + x % 256) * 3
        r, g, b = tile[pos:pos + 3]
        return r * 256 + g + b / 256 - 32768

    def height(x, z):
        lon = x / X_SCALE + ORIGIN[0]
        lat = math.radians(ORIGIN[1] - z / METERS)
        scale = 256 << Z
        tx = (lon + 180) * scale / 360 - .5
        ty = (1 - math.asinh(math.tan(lat)) / math.pi) * scale / 2 - .5
        rx, ry = math.floor(tx), math.floor(ty)
        fx, fy = tx - rx, ty - ry
        return sum(pixel(rx + dx, ry + dy) * wx * wy for dx, wx in [(0, 1-fx), (1, fx)] for dy, wy in [(0, 1-fy), (1, fy)])

    x, z, step, width, height_count = GRID
    return [round(4 * height(x + i * step, z + j * step)) for j in range(height_count) for i in range(width)]


def bounds(raw):
    return [min(p[0] for p in raw), min(p[1] for p in raw), max(p[0] for p in raw), max(p[1] for p in raw)]


def center(raw):
    x0,z0,x1,z1 = bounds(raw)
    return (x0+x1)/2, (z0+z1)/2


def number(raw, default):
    try:
        return float(raw.replace(',', '.').removesuffix(' m'))
    except (ValueError, AttributeError):
        return default


def buildings(detailed, files):
    areas, real, extras = [], {}, {}
    for path in files:
        root = ET.parse(path).getroot()
        box = root.find('bounds')
        if box is None:
            continue
        a = world(float(box.get('minlon')), float(box.get('maxlat')))
        b = world(float(box.get('maxlon')), float(box.get('minlat')))
        areas.append([*a, *b])
        nodes = {}
        for node in root.iter('node'):
            point = world(float(node.get('lon')), float(node.get('lat')))
            nodes[node.get('id')] = point
            tags = {t.get('k'): t.get('v') for t in node.iter('tag')}
            if tags.get('natural') == 'tree':
                extras[node.get('id')] = (0, 0, number(tags.get('height'), 8), [point])
            if tags.get('highway') == 'street_lamp':
                extras[node.get('id')] = (1, 0, 8, [point])
            if tags.get('highway') == 'crossing' and tags.get('crossing') != 'unmarked':
                extras[node.get('id')] = (2, 0, 0, [point])
        for way in root.iter('way'):
            tags = {t.get('k'): t.get('v') for t in way.iter('tag')}
            category = tags.get('building')
            if way.get('id') == '34329986' and tags.get('amenity') == 'fountain':
                category = 'theatre_fountain'
            if not category or category == 'no':
                continue
            pts = [nodes.get(p.get('ref')) for p in way.iter('nd')]
            if len(pts) < 4 or any(p is None for p in pts) or pts[0] != pts[-1]:
                continue
            name = tags.get('name', '')
            x0,z0,x1,z1 = bounds(pts)
            area = (x1-x0)*(z1-z0)
            if area < 13:
                continue
            style = 1 if category in {'house','detached','residential'} else 0
            if tags.get('building:material') == 'brick':
                style = 2
            if category in {'office','commercial','retail','supermarket','train_station'}:
                style = 3
            if category in {'industrial','warehouse','garage','garages','shed','hangar','service','roof'}:
                style = 4
            if name in {'Новокузнецк', 'Вокзал Новокузнецк', 'Железнодорожный вокзал'} and area > 550:
                style = 5
            if name == 'Новокузнецкий драматический театр':
                style = 6
            if style == 0 and tags.get('addr:street') in {'проспект Металлургов', 'проспект Курако'}:
                style = 1
            if category == 'theatre_fountain':
                style = 7
            levels = number(tags.get('building:levels'), 0)
            height = number(tags.get('height'), levels * 3.05 + .7 if levels else 0)
            real[way.get('id')] = (style, 0, max(0, min(height, 160)), pts)

    result = list(real.values())
    for _, _, pts in detailed:
        x, z = center(pts)
        if not any(a <= x <= b and c <= z <= d for a,c,b,d in areas):
            result.append((0, 0, 0, pts))
    return result, list(extras.values())


class Writer:
    def __init__(self, path):
        self.file = path.open('wb')

    def values(self, fmt, *values):
        self.file.write(struct.pack('<' + fmt, *values))

    def text(self, value):
        raw = value.encode('utf-8')
        self.values('I', len(raw))
        self.file.write(raw)

    def coordinates(self, points):
        self.values('I', len(points))
        for x,z in points:
            self.values('ff', x, z)

    def layer(self, objects):
        self.values('I', len(objects))
        for kind, detail, height, pts in objects:
            self.values('BBf', kind, detail, height)
            self.coordinates(pts)


def main():
    source, inputs, out = map(Path, sys.argv[1:4])
    load = lambda name: json.loads((source / (name + '.json')).read_text())
    overview, detail, routes = map(load, ['overview','world','routes'])
    out.parent.mkdir(parents=True, exist_ok=True)
    w = Writer(out)
    w.file.write(b'NKZMAP03')
    w.values('iiiii', *GRID)
    data = terrain(read_images(inputs / 'height'))
    w.values(str(len(data))+'h', *data)
    shape = lambda raw: [(k, 0, 0, pts) for k, _, pts in raw]
    road = lambda raw: [(k, b, 0, pts) for k, b, _, pts in raw]
    exact, props = buildings(detail['buildings'], sorted((inputs / 'osm').glob('*.osm')))
    for features in [shape(overview['land']), shape(overview['water']), road(overview['roads']),
                     shape(detail['land']), shape(detail['water']), road(detail['roads']), exact, props]:
        w.layer(features)
    unique = {}
    for label, kind, point in overview['labels']:
        if kind != 'city':
            unique.setdefault(label, point)
    w.values('I', len(unique))
    for label, (x,z) in unique.items():
        w.text(label)
        w.values('ff', x, z)
    w.values('I', len(routes))
    for route in routes:
        for key in ['number','start','end','description']:
            w.text(route[key])
        w.coordinates(route['geometry'])
        w.values('I', len(route['stops']))
        for stop in route['stops']:
            w.text(stop['name'])
            w.values('fffff', stop['at'], *stop['point'], *stop['platform'])
        w.values('I', len(route['streets']))
        for at, name in route['streets']:
            w.values('f', at)
            w.text(name)
    w.file.close()
    print(f'{out}: {out.stat().st_size:,} bytes')
    print(f'{len(exact)} buildings, {sum(b[2]>0 for b in exact)} surveyed heights, {len(props)} OSM props')
    print(f'Terrain {min(data)/4:.1f}–{max(data)/4:.1f} m, {GRID[2]} m grid')
    print(Counter(b[0] for b in exact))


if __name__ == '__main__':
    main()
