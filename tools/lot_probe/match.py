"""Join paired LUGraphics scene graphs and D3D9 draw traces without position heuristics."""
from pathlib import Path
from collections import defaultdict, Counter
import argparse
import csv


def records(path):
    with path.open(newline="") as stream:
        yield from csv.DictReader(stream)


def signature(row):
    return row["vertices"], row["xyzHash"]


def binding(row):
    return tuple(row[k] for k in ("vb", "ib", "vertices", "stride"))


def match(trace):
    _, _, pid, start = trace.stem.split("-")
    start = int(start)
    graphs = [p for p in trace.parent.glob(f"LU-graph-{pid}-*.csv")
              if int(p.stem.split("-")[-1]) <= start]
    if not graphs:
        raise SystemExit(f"No matching scene graph for {trace.name}")
    graph = max(graphs, key=lambda p: int(p.stem.split("-")[-1]))
    owners = defaultdict(list)
    for row in records(graph):
        owners[signature(row)].append((int(row["tick"]), int(row["lot"]), int(row["object"])))
    buffers = {binding(row): signature(row)
               for row in records(trace.with_name(trace.name.replace("LU-draws-", "LU-buffers-")))}
    draws = Counter()
    pairs = defaultdict(set)
    for row in records(trace):
        if row["kind"] != "I" or row["category"] == "unknown":
            continue
        key = binding(row)
        if key not in buffers or any(int(row[k]) for k in ("base","min","start","offset")):
            draws["unsampled"] += 1
            continue
        at = start + int(row["ms"])
        matches = {(lot, obj) for tick, lot, obj in owners.get(buffers[key], ()) if tick <= at}
        lots = {lot for lot, obj in matches}
        label = ("no match" if not lots else "multiple LOTs" if len(lots)>1 else
                 "shared LOT" if len(matches)>1 else "one candidate")
        draws[label] += 1
        pairs[key].update(matches)
    print(trace.name, "graph signatures", len(owners), "buffer bindings", len(buffers), dict(draws))
    print("VB IB vertices stride | XYZ fingerprint | object candidates | LOT candidates")
    for key, matches in pairs.items():
        if matches:
            print(*key, "|", buffers[key][1], "|", len(matches), "|", *sorted({lot for lot, obj in matches}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("traces", type=Path, nargs="+")
    for trace in parser.parse_args().traces:
        match(trace)
