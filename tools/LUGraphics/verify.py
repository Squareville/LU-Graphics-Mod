"""Cross-check client LOTs and report possible mesh matches, never infer ownership."""
from collections import Counter, defaultdict
from pathlib import Path
import argparse
import csv
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from inspect_draws import database, geometry


def records(path):
    with path.open(newline="") as stream:
        yield from csv.DictReader(stream)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("draws", nargs="*", type=Path)
    args = parser.parse_args()
    root = next((p / "res" for p in args.probe.resolve().parents if (p / "res").is_dir()), None)
    if root is None:
        parser.error("Expected a capture under the client directory containing res")
    rows = database(root)
    render = {r["id"]: r["component_id"] for r in rows("ComponentsRegistry")
              if r["component_type"] == 2}
    assets = {r["id"]: r["render_asset"] for r in rows("RenderComponent")}
    entries = list(records(args.probe))
    matched, locations = Counter(), Counter()
    for row in entries:
        lot, component = int(row["lot"]), int(row["render"])
        if render.get(lot) == component:
            matched[lot] += 1
        xyz = [row[k] for k in "xyz"]
        locations["missing" if not xyz[0] else "nonzero" if any(map(float, xyz)) else "origin"] += 1
    print(f"{sum(matched.values())}/{len(entries)} startup records agree with the database, "
          f"{len(matched)} distinct verified LOTs, node positions {dict(locations)}")
    if not matched:
        raise SystemExit("No validated LOTs")
    models = defaultdict(set)
    for lot in matched:
        asset = Path(assets.get(render[lot]) or "")
        if asset.anchor or ".." in asset.parts or asset.suffix.lower() != ".nif":
            continue
        try:
            for strip, v, p, _ in geometry(root / asset):
                models[5 if strip else 4, v, p].add(lot)
        except (OSError, ValueError, IndexError, struct.error):
            continue
    for trace in args.draws:
        if trace.stem.split("-")[2] != args.probe.stem.split("-")[2]:
            raise SystemExit("Select a capture from the same client process")
        counts = Counter((int(r["type"]), int(r["vertices"]), int(r["primitives"]))
                         for r in records(trace) if r["kind"] == "I" and r["category"] != "unknown")
        print(trace.name, "candidate LOTs by mesh size, including previous zones")
        for key, n in counts.most_common():
            if key in models:
                print(*key, n, sorted(models[key]))


if __name__ == "__main__":
    main()
