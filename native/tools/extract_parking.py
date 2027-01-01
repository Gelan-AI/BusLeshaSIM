"""Extract parking rows from the same OpenStreetMap survey used for the city."""
import argparse
import gzip
import math
from pathlib import Path
import xml.etree.ElementTree as ET

from pack_world import world


def inside(x, z, polygon):
    result = False
    for (ax, az), (bx, bz) in zip(polygon, polygon[1:]):
        if (az > z) != (bz > z) and x < ax + (bx - ax) * (z - az) / (bz - az):
            result = not result
    return result


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("osm", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
lots = {}
for path in sorted(args.osm.glob("*.osm*")):
    with (gzip.open(path, "rb") if path.suffix == ".gz" else path.open("rb")) as source:
        root = ET.parse(source).getroot()
    nodes = {node.attrib["id"]: world(float(node.attrib["lon"]), float(node.attrib["lat"]))
             for node in root.iter("node")}
    for way in root.iter("way"):
        tags = {tag.attrib["k"]: tag.attrib["v"] for tag in way.findall("tag")}
        if tags.get("amenity") != "parking" or tags.get("parking") in {"underground", "multi-storey", "rooftop"}:
            continue
        refs = [node.attrib["ref"] for node in way.findall("nd")]
        if len(refs) >= 4 and refs[0] == refs[-1] and all(ref in nodes for ref in refs):
            lots[way.attrib["id"]] = [nodes[ref] for ref in refs]

print(f"{len(lots)} mapped surface lots")
with args.output.open("w", encoding="utf-8") as output:
    for polygon in lots.values():
        a, b = max(zip(polygon, polygon[1:]), key=lambda edge: math.dist(*edge))
        length = math.dist(a, b)
        if length < 12:
            continue
        x, z = [sum(v) / len(v) for v in zip(*polygon[:-1])]
        dx, dz = (b[0] - a[0]) / length, (b[1] - a[1]) / length
        slots = min(7, int(length / 3.2))
        for slot in range(slots):
            offset = (slot - (slots - 1) / 2) * 3.2
            sx, sz = x + dx * offset, z + dz * offset
            if all(inside(sx + dz * d, sz - dx * d, polygon) for d in (-8.0, -2.6, 2.6)):
                output.write(f"{sx:.2f} {sz:.2f} {math.atan2(dz, -dx):.5f} {slot}\n")
