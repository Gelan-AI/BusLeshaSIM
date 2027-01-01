"""Find address-bearing OSM buildings and project plaques onto street-facing walls."""
import argparse
from collections import defaultdict
import gzip
import math
from pathlib import Path
import struct
import xml.etree.ElementTree as ET

from pack_world import world


def cell(p):
    return math.floor(p[0] / 48), math.floor(p[1] / 48)


def near(p, a, b):
    dx, dz = b[0]-a[0], b[1]-a[1]
    u = min(1, max(0, ((p[0]-a[0])*dx+(p[1]-a[1])*dz)/max(.001, dx*dx+dz*dz)))
    return a[0]+u*dx, a[1]+u*dz


def inside(p, polygon):
    x, z = p
    result = False
    for (a, c), (b, d) in zip(polygon, polygon[1:]):
        if (c>z)!=(d>z) and x<a+(b-a)*(z-c)/(d-c):
            result = not result
    return result


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("osm", type=Path)
parser.add_argument("map", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
raw = args.map.read_bytes()
_, _, _, width, height = struct.unpack_from("<iiiii", raw, 8)
offset = 28+width*height*2
buildings, centers, cells = [], [], defaultdict(list)
for layer in range(7):
    count, = struct.unpack_from("<I", raw, offset)
    offset += 4
    for i in range(count):
        kind, _, _, size = struct.unpack_from("<BBfI", raw, offset)
        offset += 10
        if layer==6 and size>=4 and kind!=7:
            polygon = list(struct.iter_unpack("<ff", raw[offset:offset+size*8]))
            x, z = zip(*polygon)
            center = ((min(x)+max(x))/2,(min(z)+max(z))/2)
            index = len(buildings)
            buildings.append(polygon)
            centers.append(center)
            lo,hi = cell((min(x),min(z))),cell((max(x),max(z)))
            for cx in range(lo[0],hi[0]+1):
                for cz in range(lo[1],hi[1]+1):
                    cells[cx,cz].append(index)
        offset += size*8

roads, addresses = defaultdict(dict), {}
def tags(element):
    return {t.attrib["k"]:t.attrib["v"] for t in element.findall("tag")}
def address(t):
    return t.get("addr:street") or t.get("addr:place"), t.get("addr:housenumber")

for path in sorted(args.osm.glob("*.osm*")):
    with (gzip.open(path,"rb") if path.suffix==".gz" else path.open("rb")) as source:
        root=ET.parse(source).getroot()
    nodes={}
    for node in root.iter("node"):
        p=tuple(world(float(node.attrib["lon"]),float(node.attrib["lat"])))
        nodes[node.attrib["id"]]=p
        street,number=address(tags(node))
        if street and number:
            for index in cells[cell(p)]:
                if inside(p,buildings[index]):
                    addresses.setdefault(index,(street,number))
                    break
    for way in root.iter("way"):
        t=tags(way)
        p=[nodes.get(n.attrib["ref"]) for n in way.findall("nd")]
        if not p or None in p:
            continue
        if t.get("highway") and t.get("name"):
            roads[t["name"].casefold()][way.attrib["id"]]=list(zip(p,p[1:]))
        street,number=address(t)
        if not (street and number and t.get("building") and len(p)>=4 and p[0]==p[-1]):
            continue
        x,z=zip(*p)
        mid=((min(x)+max(x))/2,(min(z)+max(z))/2)
        candidates=cells[cell(mid)]
        index=min(candidates,key=lambda i:math.dist(mid,centers[i]),default=None)
        if index is not None and math.dist(centers[index],mid)<.4:
            addresses[index]=(street,number)

rows = []
for index,(street,number) in sorted(addresses.items()):
    polygon=buildings[index]
    center=centers[index]
    line=(near(center,a,b) for path in roads[street.casefold()].values() for a,b in path)
    facing=min(line,key=lambda p:math.dist(p,center),default=None)
    best=None
    for a,b in zip(polygon,polygon[1:]):
        length=math.dist(a,b)
        if length<1.6:
            continue
        x,z=(a[0]+b[0])/2,(a[1]+b[1])/2
        nx,nz=(b[1]-a[1])/length,(a[0]-b[0])/length
        if inside((x+.4*nx,z+.4*nz),polygon):
            nx,nz=-nx,-nz
        if facing is None:
            score=-length
        else:
            fx,fz=facing[0]-x,facing[1]-z
            score=math.hypot(fx,fz)+ (45 if nx*fx+nz*fz<=0 else 0)-min(12,length)*.35
        if best is None or score<best[0]:
            best=score,x+.16*nx,z+.16*nz,math.atan2(nx,nz)
    if best:
        _,x,z,yaw=best
        label=" ".join(f"{street} {number}".split())
        rows.append(f"{x:.2f} {z:.2f} {yaw:.5f} {label}\n")
for shard in range(10):
    path=args.output.with_name(f"{args.output.stem}-{shard}{args.output.suffix}")
    path.write_text("".join(rows[shard::10]),encoding="utf-8")
