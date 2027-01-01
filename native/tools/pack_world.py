"""Combine the OSM map, official stop coordinates and Terrarium height tiles."""
from collections import Counter, defaultdict
from bisect import bisect_left
import gzip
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
# Extend the existing sampling grid west to Listvyagi and south past Sosnovy Log.
GRID = (-15516, -18800, 32, 1138, 970)
ROAD_WIDTH = (1.4, 5.4, 7.3, 9.3, 13.2, 16.3, 4)
ROAD_KIND = {'motorway': 5, 'trunk': 5, 'primary': 5, 'secondary': 4,
             'tertiary': 3, 'residential': 2, 'unclassified': 2, 'living_street': 1, 'service': 1}
LANDMARKS = {'37030524': 8, '619066812': 9, '539348867': 10, '68864302': 11, '78388978': 12,
             '81610197': 14, '89534076': 15, '89534078': 15}
FURNITURE = {'bench': 4, 'waste_basket': 5, 'bicycle_parking': 6, 'telephone': 7,
             'recycling': 17, 'drinking_water': 19, 'vending_machine': 20,
             'waste_disposal': 27, 'waste_transfer_station': 27}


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


def barrier_spans(points, gates):
    portions = []
    start = [points[0]]
    for i, (a, b) in enumerate(zip(points, points[1:])):
        distance = math.dist(a,b)
        if distance<.1:
            continue
        begin = min(.45*distance, gates[i])
        end = min(.45*distance, gates[i+1])
        if begin:
            start = [(a[0]+(b[0]-a[0])*begin/distance,a[1]+(b[1]-a[1])*begin/distance)]
        if end:
            start.append((b[0]+(a[0]-b[0])*end/distance,b[1]+(a[1]-b[1])*end/distance))
            if len(start)>1:
                portions.append(start)
            start = [b]
        else:
            start.append(b)
    if len(start)>1:
        portions.append(start)
    return portions


def buildings(detailed, files):
    areas, real, extras, names, walks, grounds, streets = [], {}, {}, {}, {}, {}, {}
    def add_name(key, tags, point):
        name = (tags.get('name:ru') or tags.get('name') or tags.get('brand') or '').strip()
        if not name or len(name) > 104:
            return
        amenity = tags.get('amenity')
        if ('shop' in tags or amenity in {'cafe', 'restaurant', 'school', 'kindergarten',
            'hospital', 'clinic', 'pharmacy', 'library', 'bank', 'post_office',
            'fuel', 'community_centre', 'theatre', 'cinema', 'marketplace', 'place_of_worship', 'bus_station'}
            or tags.get('tourism') in {'museum', 'hotel', 'gallery', 'attraction'}
            or tags.get('leisure') in {'park', 'stadium', 'sports_centre', 'playground', 'fitness_centre'}
            or tags.get('historic') in {'memorial', 'monument', 'castle'}
            or tags.get('building') in {'office', 'retail', 'commercial', 'supermarket', 'church'}):
            theme = 1 if 'shop' in tags else 2 if amenity in {'school','hospital','clinic','library'} else 3 if (
                'historic' in tags or 'leisure' in tags or tags.get('tourism') in {'museum','attraction'}
                or amenity == 'place_of_worship') else 0
            names[key] = (name, point, theme)

    def object_kind(tags):
        if tags.get('shop') in {'kiosk','newsagent'}:
            return 13
        if tags.get('tourism') == 'information' and tags.get('information') in {'board','map'}:
            return 28
        if tags.get('amenity') == 'shelter' and tags.get('shelter_type') not in {'public_transport','picnic_shelter'}:
            return 29
        if tags.get('advertising') in {'column','board','billboard'}:
            return 30
        if tags.get('amenity') in FURNITURE:
            return FURNITURE[tags['amenity']]
        if tags.get('historic') in {'memorial','monument'}:
            return 10
        if tags.get('barrier') in {'bollard','block'}:
            return 8
        if tags.get('emergency') == 'fire_hydrant':
            return 9
        if tags.get('amenity') == 'fountain':
            return 12
        if tags.get('man_made') in {'mast','tower','chimney','water_tower'} or tags.get('power') == 'tower':
            return 14
        if tags.get('playground') in {'swing','slide','climbingframe','seesaw','roundabout'}:
            return 21 + ['swing','slide','climbingframe','seesaw','roundabout'].index(tags['playground'])
        return None

    for path in files:
        if path.suffix=='.gz':
            with gzip.open(path) as source:
                root=ET.parse(source).getroot()
        else:
            root=ET.parse(path).getroot()
        box = root.find('bounds')
        if box is None:
            continue
        a = world(float(box.get('minlon')), float(box.get('maxlat')))
        b = world(float(box.get('maxlon')), float(box.get('minlat')))
        areas.append([*a, *b])
        nodes,gates = {},{}
        signals = []
        crossings = []
        for node in root.iter('node'):
            point = world(float(node.get('lon')), float(node.get('lat')))
            node_id = node.get('id')
            nodes[node_id] = point
            tags = {t.get('k'): t.get('v') for t in node.iter('tag')}
            add_name(('node', node_id), tags, point)
            if tags.get('natural') == 'tree':
                extras[node_id] = (0, 0, number(tags.get('height'), 8), [point])
            if tags.get('highway') == 'street_lamp':
                extras[node_id] = (1, 0, 8, [point])
            if tags.get('highway') == 'traffic_signals':
                signals.append(point)
            if tags.get('highway') == 'crossing' and tags.get('crossing') != 'unmarked':
                controlled = tags.get('crossing:signals') == 'yes' or tags.get('crossing') == 'traffic_signals'
                crossings.append((node_id, point, controlled, tags.get('crossing:signals') == 'no'))
            if tags.get('barrier') in {'gate','swing_gate','lift_gate','entrance','wicket_gate'}:
                gates[node_id] = min(3.2, number(tags.get('width'), 1.5 if tags.get('motor_vehicle') == 'no' else 3.6)*.5)
            kind = object_kind(tags)
            if kind is not None:
                default_h = 19 if kind == 14 else 0
                extras[node_id] = (kind, int(tags.get('man_made') == 'chimney'), number(tags.get('height'), default_h), [point])
        for node_id, point, controlled, unsignaled in crossings:
            signaled = not unsignaled and (controlled or any(math.dist(point, signal) < 14 for signal in signals))
            extras[node_id] = (3 if signaled else 2, 0, 0, [point])
        for way in root.iter('way'):
            way_id = way.get('id')
            tags = {t.get('k'): t.get('v') for t in way.iter('tag')}
            category = tags.get('building')
            if way_id == '34329986' and tags.get('amenity') == 'fountain':
                category = 'theatre_fountain'
            refs = [p.get('ref') for p in way.iter('nd')]
            pts = [nodes.get(ref) for ref in refs]
            if len(pts) < 2 or any(p is None for p in pts):
                continue
            highway = tags.get('highway', '').removesuffix('_link')
            surface = tags.get('surface')
            at_grade = tags.get('bridge','no') == 'no' and tags.get('tunnel','no') == 'no'
            if at_grade and tags.get('foot') not in {'no','private'} and (
                highway in {'footway','pedestrian','path','steps','living_street'}
                or (highway == 'cycleway' and tags.get('foot') == 'designated')):
                walk_type = 2 if tags.get('footway') == 'crossing' else 1 if surface in {'gravel','ground','unpaved','dirt'} else 0
                widths = number(tags.get('width'), 1.65 if tags.get('footway') == 'sidewalk' else 1.8)
                walks[way_id] = (walk_type, 0, max(.7, min(5., widths)), pts)
            if at_grade and highway in ROAD_KIND and tags.get('area') != 'yes':
                streets[way_id] = (ROAD_KIND[highway], 0, 0, pts)
            closed = len(pts) >= 4 and pts[0] == pts[-1]
            location = center(pts)
            if closed:
                add_name(('way', way_id), tags, location)
                leisure = tags.get('leisure')
                if leisure in {'park','garden','playground','pitch','sports_centre'} or (
                    tags.get('area') == 'yes' and highway == 'pedestrian') or tags.get('amenity') == 'parking':
                    kind = 2 if leisure == 'pitch' else 1 if leisure in {'park','garden','playground'} else 0
                    rubber = surface in {'rubber','tartan','rubberized','rubber_tiles'}
                    grounds[way_id] = (kind, int(rubber), 0, pts)
                obj = object_kind(tags)
                if obj is not None and not category:
                    extras[way_id] = (obj, 0, 0, [location])
            if tags.get('barrier') in {'fence','wall','retaining_wall','hedge'}:
                material = 2 if tags.get('barrier') == 'hedge' else int(tags.get('barrier') != 'fence')
                fence_height = number(tags.get('height'), [1.55,1.8,1.3][material])
                for part,path in enumerate(barrier_spans(pts,[gates.get(ref,0) for ref in refs])):
                    extras[(way_id,part)] = (15,material,fence_height,path)
            if not category or category == 'no' or not closed:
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
            if category == 'kiosk' or (area<36 and tags.get('shop') in {'kiosk','newsagent'}):
                style=13
            style = LANDMARKS.get(way_id, style)
            levels = number(tags.get('building:levels'), 0)
            defaults = {8: 12.1, 9: 10.1, 10: 4.5, 11: 4.9, 12: 3.6, 13: 2.85, 14: 18.4, 15: 7.5}
            height = number(tags.get('height'), levels * 3.05 + .7 if levels else defaults.get(style, 0))
            roof = {'gabled': 1, 'hipped': 2, 'pyramidal': 2, 'flat': 3}.get(tags.get('roof:shape'), 0)
            real[way_id] = (style, roof, max(0, min(height, 160)), pts)
        ways = {way.get('id'): way for way in root.iter('way')}
        for relation in root.iter('relation'):
            tags = {t.get('k'): t.get('v') for t in relation.iter('tag')}
            if tags.get('type') != 'multipolygon' or tags.get('building') in {None, 'no'}:
                continue
            for member in relation.findall('member'):
                way_id = member.get('ref')
                if member.get('role') != 'outer' or way_id not in ways or way_id in real:
                    continue
                pts = [nodes.get(p.get('ref')) for p in ways[way_id].iter('nd')]
                if len(pts)<4 or any(p is None for p in pts) or pts[0] != pts[-1]:
                    continue
                add_name(('way', way_id), tags, center(pts))
                levels = number(tags.get('building:levels'), 0)
                measured = number(tags.get('height'), levels*3.05+.7 if levels else 0)
                real[way_id] = (3 if tags.get('building') in {'commercial','retail','office'} else 0,
                                0, max(0, min(measured, 160)), pts)

    if '78388978' in real and '68864296' in walks:
        # The gate tower is at the head of the surveyed approach to the upper courtyard.
        walk = walks['68864296'][3]
        extras['fortress-gate'] = (26, 0, 0, [walk[0]])
    result = list(real.values())
    for _, _, pts in detailed:
        x, z = center(pts)
        if not any(a <= x <= b and c <= z <= d for a,c,b,d in areas):
            result.append((0, 0, 0, pts))
    return result, list(extras.values()), list(names.values()), list(walks.values()), list(grounds.values()), list(streets.values())


class RoadGrid:
    def __init__(self, roads, include_bridges=False):
        self.data = defaultdict(list)
        for kind, bridge, _, path in roads:
            if 1 <= kind <= 5 and (not bridge or include_bridges):
                for a, b in zip(path, path[1:]):
                    self.add(kind, a, b)

    def add(self, kind, a, b):
        for key in self.cells(bounds([a, b])):
            self.data[key].append((kind, a, b))

    @staticmethod
    def cells(box):
        x0,z0,x1,z1 = box
        for x in range(math.floor(x0/64), math.floor(x1/64)+1):
            for z in range(math.floor(z0/64), math.floor(z1/64)+1):
                yield x,z

    def nearby(self, point, reach):
        x,z = point
        for cell in self.cells([x-reach,z-reach,x+reach,z+reach]):
            for kind, (ax, az), (bx, bz) in self.data.get(cell, ()):
                dx,dz = bx-ax,bz-az
                span = dx*dx+dz*dz
                if span<.001:
                    continue
                t = max(0, min(1, ((x-ax)*dx+(z-az)*dz)/span))
                px,pz = ax+t*dx,az+t*dz
                distance = math.hypot(px-x,pz-z)
                if distance <= reach:
                    yield kind, (px,pz), distance, (dx,dz), span


def additional_streets(streets, road_grid):
    for kind, _, _, path in streets:
        for a,b in zip(path,path[1:]):
            dx,dz = b[0]-a[0],b[1]-a[1]
            span = dx*dx+dz*dz
            if span<9:
                continue
            gap = 2.8 if kind<=2 else 4.0
            center = ((a[0]+b[0])/2,(a[1]+b[1])/2)
            if any(abs(ex*dx+ez*dz)**2>.57*span*other for _,_,_,(ex,ez),other in road_grid.nearby(center,gap)):
                continue
            road_grid.add(kind,a,b)
            yield kind, 0, bounds([a,b]), [a,b]

def surveyed_bus_stops(files, route_rows, extra):
    stops = defaultdict(list)

    def add(name, point):
        name = name.strip()
        key = ' '.join(name.casefold().replace('ё','е').split())
        if key and all(math.dist(position, point) > 85 for _, position in stops[key]):
            stops[key].append((name, point))

    for row in route_rows:
        for stop in row['stops']:
            add(stop['name'], stop['platform'])
    for path in files:
        reader = gzip.open if path.suffix=='.gz' else open
        with reader(path,'rb') as stream:
            for _, element in ET.iterparse(stream,events=('end',)):
                if element.tag=='node':
                    tags={t.get('k'):t.get('v') for t in element.findall('tag')}
                    if tags.get('highway')=='bus_stop' or (
                        tags.get('public_transport') in {'platform','stop_position'} and tags.get('bus')=='yes'):
                        add(tags.get('name',''),world(float(element.get('lon')),float(element.get('lat'))))
                    element.clear()
                elif element.tag in {'way','relation'}:
                    element.clear()
    if extra.exists():
        for element in json.loads(extra.read_text())['elements']:
            point=element.get('center',element)
            if 'lon' in point:
                add(element.get('tags',{}).get('name',''),world(point['lon'],point['lat']))
    return sorted(item for entries in stops.values() for item in entries)


def clear_street_lamps(props, grid):
    def clearance(point):
        return min((distance-ROAD_WIDTH[kind]*.5 for kind, _, distance, _, _ in grid.nearby(point, 11)),
                   default=12)

    for kind, detail, height, points in props:
        if kind != 1 or clearance(points[0]) >= .5:
            yield kind, detail, height, points
            continue
        point = points[0]
        closest = min(grid.nearby(point, 11), key=lambda road: road[2])
        road, (x,z), _, (dx,dz), span = closest
        length = math.sqrt(span)
        edge = ROAD_WIDTH[road]*.5+.85
        candidates = [
            (x+(side*dz*(edge+extra)+dx*along)/length, z+(-side*dx*(edge+extra)+dz*along)/length)
            for side in (-1,1) for extra in (0,1.5,3.0) for along in (0,-3,3,-6,6)
        ]
        safe = [candidate for candidate in candidates if clearance(candidate) >= .5]
        if safe:
            yield kind, detail, height, [min(safe, key=lambda candidate: math.dist(point,candidate))]


def adjust_platforms(routes, grid):
    for route in routes:
        path=route['geometry']
        distances=[0]
        for a,b in zip(path,path[1:]):
            distances.append(distances[-1]+math.dist(a,b))
        for stop in route['stops']:
            x,z=stop['point']
            near=min(len(path)-2,max(0,bisect_left(distances,stop['at'])-1))
            a,b=path[max(0,near-1)],path[min(len(path)-1,near+2)]
            span=math.dist(a,b)
            if span<.1:
                continue
            dx,dz=(a[1]-b[1])/span,(b[0]-a[0])/span
            px,pz=stop['platform']
            nominal=min(15,max(5.9,abs((px-x)*dx+(pz-z)*dz)))
            for offset in range(27):
                distance=nominal+.45*offset
                candidate=(x+dx*distance,z+dz*distance)
                if all(gap > ROAD_WIDTH[kind]*.5+.65 for kind,_,gap,_,_ in grid.nearby(candidate,10)):
                    stop['platform']=candidate
                    break


def street_signs(names, buildings, road_grid):
    """Orient named places toward the closest street and move them out to the facade."""
    cell = 64
    building_cells = defaultdict(list)

    def cells(x0, z0, x1, z1):
        for x in range(math.floor(x0 / cell), math.floor(x1 / cell) + 1):
            for z in range(math.floor(z0 / cell), math.floor(z1 / cell) + 1):
                yield x, z

    for _, _, _, polygon in buildings:
        area = bounds(polygon)
        item = (area, polygon)
        for key in cells(*area):
            building_cells[key].append(item)

    def facade(x, z, dx, dz):
        for (x0, z0, x1, z1), polygon in building_cells.get((math.floor(x/cell), math.floor(z/cell)), ()):
            if not (x0 <= x <= x1 and z0 <= z <= z1):
                continue
            ahead, behind = [], 0
            for (ax, az), (bx, bz) in zip(polygon, polygon[1:]):
                ex, ez = bx-ax, bz-az
                det = dx*ez-dz*ex
                if abs(det) < .00001:
                    continue
                edge = ((ax-x)*dz-(az-z)*dx)/det
                if 0 <= edge < 1:
                    distance = ((ax-x)*ez-(az-z)*ex)/det
                    if distance<=0:
                        behind += 1
                    else:
                        span=math.hypot(ex,ez)
                        side=1 if dx*ez-dz*ex>0 else -1
                        ahead.append((distance,side*ez/span,-side*ex/span,span))
            if len(ahead) % 2 and behind:
                return min(ahead)
        return 0,dx,dz,6.

    signs, seen, per_cell = [], set(), Counter()
    for name,(x,z),theme in names:
        _, target, distance, _, _ = min((entry for entry in road_grid.nearby((x,z),105) if entry[2]>3),
                                       key=lambda entry: entry[2]+(5-entry[0])*.65, default=(0,(x+1,z),1,(),0))
        dx,dz = (target[0]-x)/distance,(target[1]-z)/distance
        depth,nx,nz,span = facade(x,z,dx,dz)
        px,pz = x+dx*depth+nx*.33,z+dz*depth+nz*.33
        if not depth and any(gap < ROAD_WIDTH[kind]*.5+.4 for kind,_,gap,_,_ in road_grid.nearby((px,pz),10)):
            continue
        identity = (name, round(px/11), round(pz/11))
        key = (round(px/8), round(pz/8))
        if identity in seen or per_cell[key] >= 2:
            continue
        width=min(6.6,max(1.7,min(span*.72, 1.9+len(name)*.12)))
        signs.append((name, px, pz, math.atan2(nx,nz), 2.65+.84*per_cell[key], width, bool(depth), theme))
        seen.add(identity)
        per_cell[key] += 1
    return signs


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
    w.file.write(b'NKZMAP06')
    w.values('iiiii', *GRID)
    data = terrain(read_images(inputs / 'height'))
    w.values(str(len(data))+'h', *data)
    shape = lambda raw: [(k, 0, 0, pts) for k, _, pts in raw]
    road = lambda raw: [(k, b, 0, pts) for k, b, _, pts in raw]
    osm=inputs/'osm'
    extracts=sorted([*osm.glob('*.osm'),*osm.glob('*.osm.gz')])
    exact, props, named_places, walkways, grounds, streets = buildings(detail['buildings'],extracts)
    city_stops=surveyed_bus_stops(extracts,routes,source/'city-stops.json')
    additions=list(additional_streets(streets,RoadGrid(detail['roads'])))
    road_grid=RoadGrid(detail['roads']+additions+overview['roads'])
    adjust_platforms(routes,road_grid)
    props=list(clear_street_lamps(props,RoadGrid(detail['roads']+additions+overview['roads'],include_bridges=True)))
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
    signs = street_signs(named_places, exact, road_grid)
    w.values('I', len(signs))
    for name, x, z, yaw, height, width, mounted, theme in signs:
        w.text(name)
        w.values('fffffBB', x, z, yaw, height, width, mounted, theme)
    for layer in (walkways, grounds, road(additions)):
        w.layer(layer)
    w.values('I',len(city_stops))
    for name,position in city_stops:
        w.text(name)
        w.values('ff',*position)
    print(f'{len(city_stops)} public bus stop locations')
    w.file.close()
    print(f'{out}: {out.stat().st_size:,} bytes')
    print(f'{len(exact)} buildings, {sum(b[2]>0 for b in exact)} surveyed heights, {len(props)} OSM props')
    print(f'{len(signs)} named places, {sum(kind==3 for kind, *_ in props)} mapped signalized crossing nodes')
    print(f'{len(walkways)} mapped footpaths, {len(grounds)} grounds, {len(additions)} additional road segments')
    print(f'Terrain {min(data)/4:.1f}–{max(data)/4:.1f} m, {GRID[2]} m grid')
    print(Counter(b[0] for b in exact))


if __name__ == '__main__':
    main()
