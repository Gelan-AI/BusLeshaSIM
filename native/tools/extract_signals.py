"""Extract vehicle signals and their mapped approaches from the city OSM survey."""
import argparse
import gzip
import math
from pathlib import Path
import xml.etree.ElementTree as ET

from pack_world import ROAD_KIND, ROAD_WIDTH, world


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("osm", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    nodes, signals, roads = {}, set(), {}
    for path in sorted(args.osm.glob("*.osm*")):
        with (gzip.open(path, "rb") if path.suffix == ".gz" else path.open("rb")) as source:
            root = ET.parse(source).getroot()
        for node in root.iter("node"):
            node_id = node.get("id")
            nodes[node_id] = world(float(node.get("lon")), float(node.get("lat")))
            if any(tag.get("k") == "highway" and tag.get("v") == "traffic_signals" for tag in node.findall("tag")):
                signals.add(node_id)
        for way in root.iter("way"):
            tags = {tag.get("k"): tag.get("v") for tag in way.findall("tag")}
            kind = ROAD_KIND.get(tags.get("highway", "").removesuffix("_link"))
            if kind:
                roads[way.get("id")] = (kind, [node.get("ref") for node in way.findall("nd")])

    approaches = {node: [] for node in signals}
    for kind, refs in roads.values():
        for i, ref in enumerate(refs):
            if ref not in signals:
                continue
            x, z = nodes[ref]
            for other in refs[max(0, i - 1):i] + refs[i + 1:i + 2]:
                if other not in nodes:
                    continue
                a, b = nodes[other]
                size = math.hypot(a - x, b - z)
                if size > 1:
                    approaches[ref].append((kind, size, (a - x) / size, (b - z) / size))

    total = 0
    with args.output.open("w", encoding="utf-8") as output:
        for ref in sorted(signals, key=int):
            axes = []
            for kind, _, dx, dz in sorted(approaches[ref], reverse=True):
                if not any(abs(dx * ax + dz * az) > .72 for _, ax, az in axes):
                    axes.append((kind, dx, dz))
            x, z = nodes[ref]
            for index, (kind, dx, dz) in enumerate(axes):
                phase = (int(ref) % 41 + index * 20.5) % 41
                stop = max((ROAD_WIDTH[k] * .5 + 2 for k, _, _ in axes), default=4) if len(axes) > 1 else 2.35
                output.write(f"{x:.2f} {z:.2f} {dx:.5f} {dz:.5f} {ROAD_WIDTH[kind] * .5:.3f} {phase:.2f} {stop:.2f}\n")
                total += 1
    print(f"{total} mapped approaches from {len(signals)} vehicle signal nodes")


if __name__ == "__main__":
    main()
