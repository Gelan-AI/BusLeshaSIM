"""Extract tram rails and trolleybus ways and service paths from the city OSM survey."""
import argparse
import gzip
from pathlib import Path
import xml.etree.ElementTree as ET

from pack_world import world


def tags(element):
    return {tag.get("k"): tag.get("v") for tag in element.findall("tag")}


def route_members(members, ways):
    """Orient consecutive ways by their shared endpoints. Split at missing ways."""
    current = []
    for index, (ref, role) in enumerate(members):
        points = ways.get(ref, ((), {}))[0]
        if len(points) < 2:
            if current:
                yield current
            current = []
            continue
        if current and current[-1][1][-1] == points[-1]:
            points = points[::-1]
        elif not current or current[-1][1][-1] != points[0]:
            if current:
                yield current
            current = []
            following = ways.get(members[index + 1][0], ((), {}))[0] if index + 1 < len(members) else ()
            if role == "backward" or (points[0] in following and points[-1] not in following):
                points = points[::-1]
        current.append((ref, points))
    if current:
        yield current


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("osm", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    nodes, ways, relations = {}, {}, {}
    for path in sorted(args.osm.glob("*.osm*")):
        with (gzip.open(path, "rb") if path.suffix == ".gz" else path.open("rb")) as source:
            root = ET.parse(source).getroot()
        for node in root.iter("node"):
            if node.get("lat") and node.get("lon"):
                nodes[node.get("id")] = world(float(node.get("lon")), float(node.get("lat")))
        for way in root.iter("way"):
            refs = tuple(node.get("ref") for node in way.findall("nd"))
            if len(refs) >= 2:
                ways[way.get("id")] = (refs, tags(way))
        for relation in root.iter("relation"):
            info = tags(relation)
            kind = info.get("route")
            if kind not in {"tram", "trolleybus"}:
                continue
            members = [(member.get("ref"), member.get("role"))
                       for member in relation.findall("member")
                       if member.get("type") == "way" and member.get("role") in {"", "forward", "backward"}]
            if members:
                relations[relation.get("id")] = (kind, members)

    ways = {key: (refs, info) for key, (refs, info) in ways.items() if all(ref in nodes for ref in refs)}
    trolley = {}
    services = set()
    for kind, members in relations.values():
        members = [(ref, role) for ref, role in members
                   if ref not in ways or (ways[ref][1].get("railway") == "tram" if kind == "tram"
                                          else "highway" in ways[ref][1])]
        for group in route_members(members, ways):
            refs = group[0][1] + tuple(node for _, points in group[1:] for node in points[1:])
            if kind == "trolleybus":
                for ref, points in group:
                    direction = 1 if points == ways[ref][0] else 2
                    trolley[ref] = trolley.get(ref, 0) | direction
            if len(refs) >= 5:
                services.add(("T" if kind == "tram" else "B", refs))

    rows = []
    for ref, (points, info) in ways.items():
        if info.get("railway") == "tram":
            rows.append(("R", 0, points))
        if ref in trolley or info.get("trolleybus") == "yes":
            mask = trolley.get(ref, 3)
            if info.get("oneway") in {"yes", "1"}:
                mask = 1
            if info.get("oneway") == "-1":
                mask = 2
            rows.append(("W", mask, points))
    rows.extend((kind, 0, points) for kind, points in sorted(services))
    with args.output.open("w", encoding="utf-8") as output:
        for kind, flags, points in rows:
            vertices = " ".join(f"{nodes[ref][0]:.2f} {nodes[ref][1]:.2f}" for ref in points)
            output.write(f"{kind} {flags} {len(points)} {vertices}\n")
    for kind in "RWBT":
        print(kind, sum(row[0] == kind for row in rows))


if __name__ == "__main__":
    main()
